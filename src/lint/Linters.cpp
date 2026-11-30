#include "Linters.h"

#include "Document.h"
#include "LanguageServers.h"
#include "SyntaxHighlighter.h"
#include "TextDocument.h"

#include <KSyntaxHighlighting/Definition>

#include <QClipboard>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPromise>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace kode::lint
{

namespace
{

// A linter of the table: what it lints (KSyntaxHighlighting's names and
// file patterns), its arguments ({file}, {build}, {temp}, {sysroot}), how
// its output reads, how to install it.
struct Tool {
    QLatin1StringView name;
    QLatin1StringView languages;
    QLatin1StringView syntaxes;
    QLatin1StringView patterns;
    QLatin1StringView arguments;
    QLatin1StringView install;
    QLatin1StringView note;
};

constexpr std::array toolTable{
    // The files of compile_commands.json, not patterns.
    Tool{
        .name = "clang-tidy"_L1,
        .languages = "C, C++, Objective-C"_L1,
        .syntaxes = "C;C++;Objective-C;Objective-C++"_L1,
        .patterns = {},
        .arguments = "-p {build} --quiet --export-fixes={temp} {sysroot} {file}"_L1,
        .install = "brew install llvm"_L1,
        .note = "Needs the project's compile_commands.json (CMake: CMAKE_EXPORT_COMPILE_COMMANDS)"_L1,
    },
    Tool{
        .name = "qmllint"_L1,
        .languages = "QML"_L1,
        .syntaxes = "QML"_L1,
        .patterns = "*.qml"_L1,
        .arguments = "--json - {imports} {file}"_L1,
        .install = {},
        .note = "Comes with Qt: add Qt's bin folder to the search folders in Language Servers"_L1,
    },
    Tool{
        .name = "ruff"_L1,
        .languages = "Python"_L1,
        .syntaxes = "Python"_L1,
        .patterns = "*.py *.pyi"_L1,
        .arguments = "check --output-format=json --no-cache {file}"_L1,
        .install = "brew install ruff"_L1,
        .note = {},
    },
    Tool{
        .name = "shellcheck"_L1,
        .languages = "Bash, sh"_L1,
        .syntaxes = "Bash"_L1,
        .patterns = "*.sh *.bash"_L1,
        .arguments = "-f json1 {file}"_L1,
        .install = "brew install shellcheck"_L1,
        .note = {},
    },
};

// A linter stopped after this long on one file.
constexpr qint32 fileTimeoutMs{300000};
// Findings told to the list at most this often while they arrive.
constexpr qint32 changedDelayMs{250};
// A project this large is linted this far.
constexpr qsizetype mostFiles{200000};

// Looked for after the search path: Xcode's tools, Homebrew's LLVM (not on PATH: keg-only).
constexpr std::array extraFolders{
    "/opt/homebrew/opt/llvm/bin"_L1,
    "/usr/local/opt/llvm/bin"_L1,
    "/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin"_L1,
};

Output outputOf(qsizetype tool)
{
    static constexpr std::array outputs{Output::ClangTidy, Output::Qmllint, Output::Ruff, Output::Shellcheck};
    return tool >= 0 && tool < qsizetype{outputs.size()} ? outputs.at(static_cast<std::size_t>(tool))
                                                         : Output::Compiler;
}

QStringList words(QLatin1StringView text, char separator)
{
    return QString{text}.split(QLatin1Char{separator}, Qt::SkipEmptyParts);
}

// The newest folder under `root` or `root`/build holding `name`, `root`'s
// own first.
QString buildFolderWith(const QString &root, const QString &name)
{
    for (const QString &folder : {root, root + u"/build"_s}) {
        if (QFileInfo::exists(folder + u'/' + name)) {
            return folder;
        }
    }
    QFileInfoList found;
    for (const QString &parent : {root, root + u"/build"_s}) {
        for (const QFileInfo &folder : QDir{parent}.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (const QFileInfo file{folder.filePath() + u'/' + name}; file.isFile()) {
                found.append(file);
            }
        }
    }
    const auto newest{std::ranges::max_element(found, {}, [](const QFileInfo &file) { return file.lastModified(); })};
    return newest != found.cend() ? newest->absolutePath() : QString{};
}

bool under(const QString &file, const QString &folder)
{
    return !folder.isEmpty() && file.startsWith(folder + u'/');
}

// The project's git submodules (its .gitmodules' paths): others' code, not linted.
QStringList submodules(const QString &root)
{
    QFile file{root + u"/.gitmodules"_s};
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    QStringList folders;
    const QStringList lines{QString::fromUtf8(file.readAll()).split(u'\n')};
    for (const QString &line : lines) {
        const QString trimmed{line.trimmed()};
        if (!trimmed.startsWith(u"path"_s)) {
            continue;
        }
        const qsizetype equals{trimmed.indexOf(u'=')};
        if (equals < 0 || trimmed.first(equals).trimmed() != u"path"_s) {
            continue;
        }
        folders.append(QDir::cleanPath(root + u'/' + trimmed.sliced(equals + 1).trimmed()));
    }
    return folders;
}

// The sources of a compilation database under `root` (not in `skipped`), once each.
QStringList databaseFiles(const QString &database, const QString &root, const QStringList &skipped)
{
    QFile file{database + u"/compile_commands.json"_s};
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QStringList files;
    const QJsonArray entries = QJsonDocument::fromJson(file.readAll()).array();
    for (const auto &entry : entries) {
        const QString path{QFileInfo{QDir{entry[u"directory"_s].toString()}.absoluteFilePath(entry[u"file"_s].toString()
                                     )}
                               .canonicalFilePath()};
        const bool skip{std::ranges::any_of(skipped, [&path](const QString &folder) { return under(path, folder); })};
        if (under(path, root) && !skip) {
            files.append(path);
        }
    }
    files.removeDuplicates();
    return files;
}

// Folders of what is built or fetched, not written (as ⌘K's).
bool leftOut(const QString &name)
{
    static constexpr std::array names{u".git", u"node_modules", u"build"};
    return std::ranges::contains(names, QStringView{name}) || name.startsWith(u"cmake-build-"_s);
}

// The project's files (not hidden, none in `skipped`), without walking into links to folders.
QStringList projectFiles(const QString &root, const QStringList &skipped)
{
    QStringList files;
    QStringList folders{root};
    while (!folders.isEmpty() && files.size() < mostFiles) {
        const QString current{folders.takeLast()};
        for (const QFileInfo &entry : QDir{current}.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (!entry.isDir()) {
                files.append(entry.filePath());
            } else if (!entry.isSymLink() && !leftOut(entry.fileName()) && !skipped.contains(entry.filePath())) {
                folders.append(entry.filePath());
            }
        }
    }
    return files;
}

bool matches(const QString &name, const QStringList &patterns)
{
    return std::ranges::any_of(patterns, [&name](const QString &pattern) { return QDir::match(pattern, name); });
}

// The fix's edits to one file, from the last: each applied to the text before it.
QString applied(QString text, QList<FileEdit> edits)
{
    std::ranges::sort(edits, std::ranges::greater{}, &FileEdit::start);
    for (const FileEdit &edit : std::as_const(edits)) {
        text.replace(edit.start, edit.count, edit.text);
    }
    return text;
}

// The files to lint under `root`: the compilation database's for plan
// `database` (-1: none), the rest by each plan's patterns.
QmllintOptions qmllintOptions(const QString &build)
{
    QmllintOptions options;
    if (build.isEmpty()) {
        return options;
    }
    options.others << u"-I"_s << build;
    QDirIterator responses{build, {u"*.rsp"_s}, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories};
    while (responses.hasNext()) {
        const QFileInfo response{responses.nextFileInfo()};
        // `<target>.rsp`; `_json` and `_module` are the same module's other runs.
        if (response.dir().dirName() != u"qmllint"_s || response.baseName().endsWith(u"_json"_s) ||
            response.baseName().endsWith(u"_module"_s)) {
            continue;
        }
        QFile file{response.filePath()};
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QmllintModule module{qmllintModule(file.readAll())};
        for (const QString &qml : module.files) {
            options.byFile.insert(QFileInfo{qml}.canonicalFilePath(), module.options);
        }
        for (qsizetype index{0}; index + 1 < module.options.size(); ++index) {
            const QString &path{module.options.at(index + 1)};
            if (module.options.at(index) == u"-I"_s && !options.others.contains(path)) {
                options.others << u"-I"_s << path;
            }
        }
    }
    return options;
}

QList<Linters::Job> jobsIn(
    const QString &root,
    const QString &build,
    const QString &compileDatabase,
    const QList<std::pair<QStringList, qsizetype>> &patterns,
    std::pair<qsizetype, qsizetype> special
)
{
    const auto [database, qmllint]{special};
    const QmllintOptions qml{qmllint >= 0 ? qmllintOptions(build) : QmllintOptions{}};
    QStringList skipped{submodules(root)};
    if (!build.isEmpty()) {
        skipped.append(build);
    }
    QList<Linters::Job> jobs;
    if (database >= 0) {
        for (const QString &file : databaseFiles(compileDatabase, root, skipped)) {
            jobs.append({.file = file, .options = {}, .plan = database});
        }
    }
    for (const QString &path : projectFiles(root, skipped)) {
        const QString name{QFileInfo{path}.fileName()};
        const auto plan{std::ranges::find_if(patterns, [&name](const auto &each) { return matches(name, each.first); })
        };
        if (plan == patterns.cend()) {
            continue;
        }
        jobs.append({
            .file = path,
            .options = plan->second == qmllint ? qml.byFile.value(path, qml.others) : QStringList{},
            .plan = plan->second,
        });
    }
    return jobs;
}

// The SDK's folder (Homebrew's clang-tidy does not know its headers by itself).
QString sdkPath()
{
    if (!QFileInfo::exists(u"/usr/bin/xcrun"_s)) {
        return {};
    }
    QProcess xcrun;
    xcrun.start(u"/usr/bin/xcrun"_s, {u"--show-sdk-path"_s});
    return xcrun.waitForFinished(5000) ? QString::fromUtf8(xcrun.readAllStandardOutput()).trimmed() : QString{};
}

// Where `at` goes after `edits` (sorted, apart) are made.
qsizetype movedThrough(const QList<FileEdit> &edits, qsizetype at)
{
    qsizetype shift{0};
    for (const FileEdit &edit : edits) {
        if (edit.start + edit.count <= at) {
            shift += edit.text.size() - edit.count;
        } else if (edit.start < at) {
            return edit.start + edit.text.size() + shift;
        }
    }
    return at + shift;
}

// `file`'s linter's output read; `file` itself read too, so it has a hash
// even without findings.
Parsed parse(Output output, const QByteArray &bytes, const QString &file, const QString &name)
{
    const QString folder{QFileInfo{file}.path()};
    Sources sources;
    static_cast<void>(sources.text(file));
    QList<Finding> findings;
    switch (output) {
    case Output::ClangTidy:
        findings = clangTidyFindings(bytes, sources);
        break;
    case Output::Qmllint:
        findings = qmllintFindings(bytes, sources);
        break;
    case Output::Ruff:
        findings = ruffFindings(bytes, sources);
        break;
    case Output::Shellcheck:
        findings = shellcheckFindings(bytes, folder, sources);
        break;
    case Output::Compiler:
        findings = compilerFindings(bytes, folder, name, sources);
        break;
    }
    // Paths as the file system has them (/var is /private/var): a linter may
    // resolve links (clang-tidy's BuildDirectory), the project's root is.
    QHash<QString, QString> canonical;
    const auto real{[&canonical](const QString &path) {
        auto found{canonical.find(path)};
        if (found == canonical.end()) {
            const QString resolved{QFileInfo{path}.canonicalFilePath()};
            found = canonical.insert(path, resolved.isEmpty() ? path : resolved);
        }
        return *found;
    }};
    for (Finding &finding : findings) {
        describe(finding, sources);
        finding.file = real(finding.file);
        for (FileEdit &edit : finding.fix) {
            edit.file = real(edit.file);
        }
    }
    QHash<QString, size_t> hashes;
    const QHash<QString, size_t> read{sources.hashes()};
    for (auto hash{read.cbegin()}; hash != read.cend(); ++hash) {
        hashes.insert(real(hash.key()), hash.value());
    }
    return {.findings = std::move(findings), .hashes = std::move(hashes)};
}

// What a project's context reads on a worker.
constexpr quint64 ReadQml{1U << 0U};
constexpr quint64 ReadDatabase{1U << 1U};

// The project a file is in: the nearest folder with a .git, else its own.
QString projectOf(const QString &file)
{
    QDir folder{QFileInfo{file}.path()};
    const QString own{folder.path()};
    while (true) {
        if (QFileInfo::exists(folder.filePath(u".git"_s))) {
            return folder.path();
        }
        if (!folder.cdUp()) {
            return own;
        }
    }
}

} // namespace

Linters::Linters(lsp::LanguageServers &servers, QObject *parent) : QObject(parent), m_servers{&servers}
{
    connect(&servers, &lsp::LanguageServers::serversChanged, this, &Linters::detect);
    m_changed.setSingleShot(true);
    m_changed.setInterval(changedDelayMs);
    connect(&m_changed, &QTimer::timeout, this, &Linters::findingsChanged);
    detect();
}

Linters::~Linters()
{
    for (const auto *const runs : {&m_running, &m_files}) {
        for (const std::unique_ptr<Run> &run : *runs) {
            run->process->disconnect(this);
            run->process->kill();
            run->process->waitForFinished(100);
        }
    }
}

QStringList Linters::folders() const
{
    QStringList folders{m_servers->searchPath()};
    std::ranges::copy(extraFolders, std::back_inserter(folders));
    return folders;
}

void Linters::detect()
{
    const QStringList searched{folders()};
    m_found.clear();
    m_tools.clear();
    for (const Tool &tool : toolTable) {
        const QString path{QStandardPaths::findExecutable(QString{tool.name}, searched)};
        if (!path.isEmpty()) {
            m_found.insert(QString{tool.name}, path);
        }
        m_tools.append(QVariantMap{
            {u"name"_s, QString{tool.name}},
            {u"languages"_s, QString{tool.languages}},
            {u"path"_s, path},
            {u"install"_s, QString{tool.install}},
            {u"note"_s, QString{tool.note}},
        });
    }
    // Each project's linters again.
    m_contexts.clear();
    m_customFound.clear();
    for (const QVariant &item : std::as_const(m_customLinters)) {
        QVariantMap custom{item.toMap()};
        const QStringList line{QProcess::splitCommand(custom.value(u"command"_s).toString())};
        QString program{line.value(0)};
        if (program.startsWith(u'~')) {
            program = QDir::homePath() + program.sliced(1);
        }
        const QString path{
            program.contains(u'/') ? (QFileInfo{program}.isExecutable() ? program : QString{})
                                   : QStandardPaths::findExecutable(program, searched)
        };
        custom.insert(u"path"_s, path);
        m_customFound.append(custom);
    }
    emit toolsChanged();
}

void Linters::setCustomLinters(const QVariantList &linters)
{
    if (linters == m_customLinters) {
        return;
    }
    m_customLinters = linters;
    emit customLintersChanged();
    detect();
}

void Linters::copyInstallCommand(qint32 index)
{
    if (index >= 0 && index < static_cast<qint32>(toolTable.size())) {
        QGuiApplication::clipboard()->setText(QString{toolTable.at(static_cast<std::size_t>(index)).install});
    }
}

QList<Linters::Plan> Linters::plans(const QString &compileDatabase, QStringList &notes) const
{
    QList<Plan> plans;
    QStringList customSyntaxes;
    for (const QVariant &item : std::as_const(m_customFound)) {
        const QVariantMap custom{item.toMap()};
        const QString syntax{custom.value(u"syntax"_s).toString()};
        QStringList line{QProcess::splitCommand(custom.value(u"command"_s).toString())};
        if (custom.value(u"path"_s).toString().isEmpty() || line.isEmpty()) {
            notes.append(tr("%1: “%2” was not found").arg(syntax, line.value(0)));
            continue;
        }
        customSyntaxes.append(syntax);
        line.removeFirst();
        plans.append({
            .name = QFileInfo{custom.value(u"path"_s).toString()}.fileName(),
            .program = custom.value(u"path"_s).toString(),
            .arguments = line,
            .patterns = SyntaxHighlighter::definitionForName(syntax).extensions(),
            .tool = -1,
        });
    }
    for (qsizetype index{0}; index < qsizetype{toolTable.size()}; ++index) {
        const Tool &tool{toolTable.at(static_cast<std::size_t>(index))};
        const QStringList syntaxes{words(tool.syntaxes, ';')};
        const bool replaced{std::ranges::any_of(syntaxes, [&customSyntaxes](const QString &syntax) {
            return customSyntaxes.contains(syntax);
        })};
        const QString program{m_found.value(QString{tool.name})};
        if (replaced || program.isEmpty()) {
            continue;
        }
        if (outputOf(index) == Output::ClangTidy && compileDatabase.isEmpty()) {
            notes.append(tr("clang-tidy: no compile_commands.json in the project or its build folders"));
            continue;
        }
        plans.append({
            .name = QString{tool.name},
            .program = program,
            .arguments = QProcess::splitCommand(QString{tool.arguments}),
            .patterns = words(tool.patterns, ' '),
            .tool = index,
        });
    }
    return plans;
}

bool Linters::analyze(const QUrl &folder)
{
    stop();
    const QString root{QFileInfo{folder.toLocalFile()}.canonicalFilePath()};
    if (!folder.isLocalFile() || root.isEmpty() || !QFileInfo{root}.isDir()) {
        return false;
    }
    m_root = root;
    // This project's findings go; other projects' (their windows', files linted alone) stay.
    QStringList cleared;
    for (const Finding &finding : std::as_const(m_findings)) {
        if (under(finding.file, root) && !cleared.contains(finding.file)) {
            cleared.append(finding.file);
        }
    }
    m_findings.removeIf([&root](const Finding &finding) { return under(finding.file, root); });
    m_seen.removeIf([&root](const QString &key) { return under(key, root); });
    m_hashes.removeIf([&root](const auto &hash) { return under(hash.key(), root); });
    m_notes.clear();
    m_done = 0;
    m_total = 0;
    m_build = QFileInfo{buildFolderWith(root, u"CMakeCache.txt"_s)}.canonicalFilePath();
    m_compileDatabase = QFileInfo{buildFolderWith(root, u"compile_commands.json"_s)}.canonicalFilePath();
    m_plans = plans(m_compileDatabase, m_notes);
    emit findingsChanged();
    if (!cleared.isEmpty()) {
        emit filesLinted(cleared);
    }
    if (m_plans.isEmpty()) {
        m_notes.append(tr("No linter found for this project's languages (Settings > Linters)"));
        emit progressChanged();
        return false;
    }
    if (m_sysroot.isEmpty()) {
        m_sysroot = sdkPath();
    }
    m_flags |= Listing;
    emit progressChanged();

    // The project's files are listed on a worker.
    QList<std::pair<QStringList, qsizetype>> patterns;
    qsizetype database{-1};
    qsizetype qmllint{-1};
    for (qsizetype index{0}; index < m_plans.size(); ++index) {
        const Output output{outputOf(m_plans.at(index).tool)};
        if (output == Output::ClangTidy) {
            database = index;
            continue;
        }
        if (output == Output::Qmllint) {
            qmllint = index;
        }
        patterns.append({m_plans.at(index).patterns, index});
    }
    QPromise<QList<Job>> promise;
    QFuture<QList<Job>> future{promise.future()};
    QThreadPool::globalInstance()->start([promise = std::move(promise),
                                          root,
                                          build = m_build,
                                          compileDatabase = m_compileDatabase,
                                          patterns,
                                          special = std::pair{database, qmllint}]() mutable {
        promise.start();
        QList<Job> jobs{jobsIn(root, build, compileDatabase, patterns, special)};
        promise.addResult(std::move(jobs));
        promise.finish();
    });
    future.then(this, [this, generation = m_generation](QList<Job> jobs) { listed(generation, std::move(jobs)); });
    return true;
}

void Linters::stop()
{
    ++m_generation;
    m_queue.clear();
    for (const std::unique_ptr<Run> &run : m_running) {
        run->process->disconnect(this);
        run->process->kill();
        run->process->waitForFinished(100);
    }
    m_running.clear();
    m_parsing = 0;
    const bool wasRunning{(m_flags & Listing) != 0U};
    m_flags &= ~Listing;
    if (wasRunning || m_total > m_done) {
        m_total = m_done;
    }
    emit progressChanged();
}

void Linters::listed(quint64 generation, QList<Job> jobs)
{
    if (generation != m_generation) {
        return;
    }
    m_flags &= ~Listing;
    m_queue = std::move(jobs);
    m_total = static_cast<qint32>(m_queue.size());
    emit progressChanged();
    startNext();
}

QStringList
Linters::argumentsFor(const Plan &plan, const Job &job, const QString &compileDatabase, const QString &temp) const
{
    QStringList arguments;
    for (const QString &argument : plan.arguments) {
        if (argument == u"{sysroot}"_s) {
            if (!m_sysroot.isEmpty()) {
                arguments.append(u"--extra-arg=-isysroot"_s + m_sysroot);
            }
        } else if (argument == u"{imports}"_s) {
            arguments.append(job.options);
        } else {
            QString resolved{argument};
            resolved.replace(u"{file}"_s, job.file);
            resolved.replace(u"{build}"_s, compileDatabase);
            resolved.replace(u"{temp}"_s, temp);
            arguments.append(resolved);
        }
    }
    return arguments;
}

std::unique_ptr<Linters::Run> Linters::launch(Job job, Plan plan, const QString &compileDatabase)
{
    auto run{std::make_unique<Run>()};
    QString temp;
    if (outputOf(plan.tool) == Output::ClangTidy) {
        run->temp = std::make_unique<QTemporaryDir>();
        temp = run->temp->filePath(u"fixes.yaml"_s);
    }
    const QStringList arguments{argumentsFor(plan, job, compileDatabase, temp)};
    run->process = std::make_unique<QProcess>();
    QProcess &process{*run->process};
    process.setWorkingDirectory(QFileInfo{job.file}.path());
    QProcessEnvironment environment{QProcessEnvironment::systemEnvironment()};
    environment.insert(u"PATH"_s, folders().join(u':') + u":/usr/bin:/bin:/usr/sbin:/sbin"_s);
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.setProgram(plan.program);
    process.setArguments(arguments);
    QTimer::singleShot(fileTimeoutMs, &process, [&process] { process.kill(); });
    run->job = std::move(job);
    run->plan = std::move(plan);
    return run;
}

void Linters::startNext()
{
    const auto most{static_cast<std::size_t>(std::max(1, QThread::idealThreadCount()))};
    while (m_running.size() < most && !m_queue.isEmpty()) {
        Job job{m_queue.takeFirst()};
        const Plan plan{m_plans.at(job.plan)};
        std::unique_ptr<Run> run{launch(std::move(job), plan, m_compileDatabase)};
        QProcess &process{*run->process};
        Run *const started{run.get()};
        const quint64 generation{m_generation};
        connect(&process, &QProcess::finished, this, [this, started, generation] { finished(started, generation); });
        connect(&process, &QProcess::errorOccurred, this, [this, started, generation](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                finished(started, generation);
            }
        });
        process.start();
        process.closeWriteChannel();
        m_running.push_back(std::move(run));
    }
}

QFuture<Parsed> Linters::parseOutput(std::unique_ptr<Run> done, QStringList *notes)
{
    const Output output{outputOf(done->plan.tool)};
    QByteArray bytes{done->process->readAllStandardOutput()};
    if (output == Output::ClangTidy && done->temp != nullptr) {
        QFile fixes{done->temp->filePath(u"fixes.yaml"_s)};
        bytes = fixes.open(QIODevice::ReadOnly) ? fixes.readAll() : QByteArray{};
    }
    if (done->process->error() == QProcess::FailedToStart && notes != nullptr) {
        notes->append(tr("%1 did not start: %2").arg(done->plan.name, done->process->errorString()));
    }
    done->process->disconnect(this);
    done->process.release()->deleteLater();
    // Parsed on a worker: the files it points into are read there.
    QPromise<Parsed> promise;
    QFuture<Parsed> future{promise.future()};
    QThreadPool::globalInstance()->start([promise = std::move(promise),
                                          bytes = std::move(bytes),
                                          file = done->job.file,
                                          name = done->plan.name,
                                          kind = static_cast<qint64>(output)]() mutable {
        promise.start();
        promise.addResult(parse(static_cast<Output>(kind), bytes, file, name));
        promise.finish();
    });
    return future;
}

void Linters::finished(Run *run, quint64 generation)
{
    if (generation != m_generation) {
        return;
    }
    const auto found{std::ranges::find_if(m_running, [run](const std::unique_ptr<Run> &each) {
        return each.get() == run;
    })};
    if (found == m_running.end()) {
        return;
    }
    std::unique_ptr<Run> done{std::move(*found)};
    m_running.erase(found);
    QFuture<Parsed> future{parseOutput(std::move(done), &m_notes)};
    ++m_parsing;
    future.then(this, [this, generation](Parsed result) { parsed(generation, std::move(result)); });
    startNext();
}

void Linters::parsed(quint64 generation, Parsed parsed)
{
    if (generation != m_generation) {
        return;
    }
    --m_parsing;
    for (Finding &finding : parsed.findings) {
        // The project's files only (not the system's headers), each finding once
        // (a header's come with each source including it).
        if (!under(QDir::cleanPath(finding.file), m_root) || under(finding.file, m_build)) {
            continue;
        }
        const QString key{u"%1:%2:%3:%4"_s.arg(finding.file).arg(finding.start).arg(finding.code, finding.message)};
        if (m_seen.contains(key)) {
            continue;
        }
        m_seen.insert(key);
        m_findings.append(std::move(finding));
    }
    for (auto hash{parsed.hashes.cbegin()}; hash != parsed.hashes.cend(); ++hash) {
        m_hashes.insert(hash.key(), hash.value());
    }
    emit filesLinted(parsed.hashes.keys());
    fileDone();
}

void Linters::fileDone()
{
    ++m_done;
    emit progressChanged();
    if (!m_changed.isActive()) {
        m_changed.start();
    }
    if (!analyzing()) {
        m_changed.stop();
        emit findingsChanged();
    }
}

Linters::Applied Linters::apply(QList<qsizetype> indices)
{
    std::ranges::sort(indices);
    indices.erase(std::ranges::unique(indices).begin(), indices.end());
    // Each file's edits, and the findings that made them.
    QHash<QString, QList<FileEdit>> byFile;
    QHash<QString, QList<qsizetype>> findingsOf;
    for (const qsizetype index : std::as_const(indices)) {
        if (index < 0 || index >= m_findings.size()) {
            continue;
        }
        for (const FileEdit &edit : m_findings.at(index).fix) {
            byFile[edit.file].append(edit);
            QList<qsizetype> &findings{findingsOf[edit.file]};
            if (findings.isEmpty() || findings.last() != index) {
                findings.append(index);
            }
        }
    }
    Applied applied;
    QSet<qsizetype> made;
    QSet<qsizetype> failed;
    QStringList changed;
    for (auto file{byFile.begin()}; file != byFile.end(); ++file) {
        std::ranges::sort(*file, {}, &FileEdit::start);
        const bool ok{applyToFile(file.key(), *file)};
        if (ok) {
            changed.append(file.key());
        }
        for (const qsizetype index : findingsOf.value(file.key())) {
            (ok ? made : failed).insert(index);
        }
        if (!ok) {
            continue;
        }
        moveFindings(file.key(), *file);
    }
    // A fix over two files made in one only: made, as far as it went.
    made.subtract(failed);
    applied.made = made.size();
    applied.left = failed.size();
    QList<qsizetype> gone{made.cbegin(), made.cend()};
    std::ranges::sort(gone, std::ranges::greater{});
    for (const qsizetype index : std::as_const(gone)) {
        m_findings.removeAt(index);
    }
    emit findingsChanged();
    emit filesLinted(changed);
    return applied;
}

void Linters::setLintFiles(bool lint)
{
    if (lint == lintFiles()) {
        return;
    }
    m_flags = lint ? (m_flags | LintFiles) : (m_flags & ~LintFiles);
    emit lintFilesChanged();
}

void Linters::lintFile(const QString &file)
{
    const QString path{QFileInfo{file}.canonicalFilePath()};
    if (!lintFiles() || path.isEmpty()) {
        return;
    }
    const QString root{projectOf(path)};
    auto context{m_contexts.find(root)};
    if (context == m_contexts.end()) {
        Context made;
        made.build = QFileInfo{buildFolderWith(root, u"CMakeCache.txt"_s)}.canonicalFilePath();
        made.compileDatabase = QFileInfo{buildFolderWith(root, u"compile_commands.json"_s)}.canonicalFilePath();
        QStringList notes;
        made.plans = plans(made.compileDatabase, notes);
        made.skipped = submodules(root);
        if (!made.build.isEmpty()) {
            made.skipped.append(made.build);
        }
        context = m_contexts.insert(root, std::move(made));
    }
    if ((context->flags & ContextRead) != 0U) {
        startFile(root, path);
        return;
    }
    if (!context->waiting.contains(path)) {
        context->waiting.append(path);
    }
    if ((context->flags & ContextReading) != 0U) {
        return;
    }
    context->flags |= ContextReading;
    if (m_sysroot.isEmpty()) {
        m_sysroot = sdkPath();
    }
    // What to read: qmllint's options, the compilation database's files.
    const auto reads{[&context](Output output) {
        return std::ranges::any_of(context->plans, [output](const Plan &plan) {
            return outputOf(plan.tool) == output;
        });
    }};
    const quint64 wanted{(reads(Output::Qmllint) ? ReadQml : 0U) | (reads(Output::ClangTidy) ? ReadDatabase : 0U)};
    // Its compilation database and qmllint's options are read on a worker.
    QPromise<std::pair<QmllintOptions, QSet<QString>>> promise;
    auto future{promise.future()};
    QThreadPool::globalInstance()->start([promise = std::move(promise),
                                          root,
                                          build = context->build,
                                          database = context->compileDatabase,
                                          skipped = context->skipped,
                                          wanted]() mutable {
        promise.start();
        const QStringList files{(wanted & ReadDatabase) != 0U ? databaseFiles(database, root, skipped) : QStringList{}};
        promise.addResult(std::pair{
            (wanted & ReadQml) != 0U ? qmllintOptions(build) : QmllintOptions{},
            QSet<QString>{files.cbegin(), files.cend()},
        });
        promise.finish();
    });
    future.then(this, [this, root](std::pair<QmllintOptions, QSet<QString>> read) {
        contextRead(root, std::move(read.first), std::move(read.second));
    });
}

void Linters::contextRead(const QString &root, QmllintOptions qml, QSet<QString> database)
{
    const auto context{m_contexts.find(root)};
    // Read again since (another linter installed): asked for again as it opens or saves.
    if (context == m_contexts.end() || (context->flags & ContextReading) == 0U) {
        return;
    }
    context->qml = std::move(qml);
    context->database = std::move(database);
    context->flags = ContextRead;
    const QStringList waiting{std::exchange(context->waiting, {})};
    for (const QString &file : waiting) {
        startFile(root, file);
    }
}

void Linters::startFile(const QString &root, const QString &file)
{
    const Context &context{m_contexts.value(root)};
    if (std::ranges::any_of(context.skipped, [&file](const QString &folder) { return under(file, folder); })) {
        return;
    }
    const QString name{QFileInfo{file}.fileName()};
    const auto plan{std::ranges::find_if(context.plans, [&context, &file, &name](const Plan &each) {
        return outputOf(each.tool) == Output::ClangTidy ? context.database.contains(file)
                                                        : matches(name, each.patterns);
    })};
    if (plan == context.plans.cend()) {
        return;
    }
    // A run on its older text gives way.
    const auto older{std::ranges::find_if(m_files, [&file](const std::unique_ptr<Run> &run) {
        return run->job.file == file;
    })};
    if (older != m_files.end()) {
        (*older)->process->disconnect(this);
        (*older)->process->kill();
        (*older)->process.release()->deleteLater();
        m_files.erase(older);
    }
    Job job{
        .file = file,
        .options = outputOf(plan->tool) == Output::Qmllint ? context.qml.byFile.value(file, context.qml.others)
                                                           : QStringList{},
        .plan = 0,
    };
    std::unique_ptr<Run> run{launch(std::move(job), *plan, context.compileDatabase)};
    run->root = root;
    Run *const started{run.get()};
    QProcess &process{*run->process};
    connect(&process, &QProcess::finished, this, [this, started] { runFinished(started); });
    connect(&process, &QProcess::errorOccurred, this, [this, started](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            runFinished(started);
        }
    });
    process.start();
    process.closeWriteChannel();
    m_files.push_back(std::move(run));
}

void Linters::runFinished(Run *run)
{
    const auto found{std::ranges::find_if(m_files, [run](const std::unique_ptr<Run> &each) {
        return each.get() == run;
    })};
    if (found == m_files.end()) {
        return;
    }
    std::unique_ptr<Run> done{std::move(*found)};
    m_files.erase(found);
    const QString file{done->job.file};
    QFuture<Parsed> future{parseOutput(std::move(done), nullptr)};
    future.then(this, [this, file](Parsed result) { fileParsed(file, std::move(result)); });
}

void Linters::fileParsed(const QString &file, Parsed parsed)
{
    // Its findings replace those it had (another file's, as a header's, stay theirs).
    const auto key{[](const Finding &finding) {
        return u"%1:%2:%3:%4"_s.arg(finding.file).arg(finding.start).arg(finding.code, finding.message);
    }};
    for (const Finding &finding : std::as_const(m_findings)) {
        if (finding.file == file) {
            m_seen.remove(key(finding));
        }
    }
    m_findings.removeIf([&file](const Finding &finding) { return finding.file == file; });
    for (Finding &finding : parsed.findings) {
        if (finding.file != file || m_seen.contains(key(finding))) {
            continue;
        }
        m_seen.insert(key(finding));
        m_findings.append(std::move(finding));
    }
    m_hashes.insert(file, parsed.hashes.value(file));
    emit findingsChanged();
    emit filesLinted({file});
}

std::optional<QList<TextDocument::Diagnostic>>
Linters::diagnosticsFor(const QString &file, const TextDocument &text) const
{
    const auto hash{m_hashes.constFind(file)};
    if (hash == m_hashes.cend()) {
        return QList<TextDocument::Diagnostic>{};
    }
    if (qHash(text.text().toUtf8()) != *hash) {
        return std::nullopt;
    }
    QList<TextDocument::Diagnostic> diagnostics;
    for (const Finding &finding : m_findings) {
        if (finding.file != file) {
            continue;
        }
        TextDocument::Diagnostic diagnostic{
            .message = finding.message,
            .source = finding.source,
            .code = finding.code,
            .link = finding.link,
            .fixes = {},
            .start = finding.start,
            .end = std::max(finding.end, finding.start),
            .severity = finding.severity,
        };
        // Its fix where it changes only this file (Quick Fix, the tip's Fix).
        const bool here{std::ranges::all_of(finding.fix, [&file](const FileEdit &edit) { return edit.file == file; })};
        if (!finding.fix.isEmpty() && here) {
            TextDocument::Fix fix{.title = tr("Fix: %1").arg(finding.message.section(u'\n', 0, 0)), .changes = {}};
            std::ranges::transform(finding.fix, std::back_inserter(fix.changes), [](const FileEdit &edit) {
                return TextDocument::Change{.range = {.position = edit.start, .count = edit.count}, .text = edit.text};
            });
            diagnostic.fixes.append(std::move(fix));
        }
        diagnostics.append(std::move(diagnostic));
    }
    return diagnostics;
}

void Linters::moveFindings(const QString &file, const QList<FileEdit> &edits)
{
    for (Finding &finding : m_findings) {
        if (finding.file == file) {
            finding.start = movedThrough(edits, finding.start);
            finding.end = movedThrough(edits, finding.end);
        }
        for (FileEdit &edit : finding.fix) {
            if (edit.file == file) {
                const qsizetype end{movedThrough(edits, edit.start + edit.count)};
                edit.start = movedThrough(edits, edit.start);
                edit.count = end - edit.start;
            }
        }
    }
}

bool Linters::applyToFile(const QString &file, QList<FileEdit> edits)
{
    const auto expected{m_hashes.constFind(file)};
    if (expected == m_hashes.cend()) {
        return false;
    }
    Document *const document{m_finder ? m_finder(file) : nullptr};
    if (document != nullptr && !document->loading()) {
        TextDocument *const text{document->textDocument()};
        if (qHash(text->text().toUtf8()) != *expected) {
            return false;
        }
        QList<TextDocument::Change> changes;
        changes.reserve(edits.size());
        std::ranges::transform(edits, std::back_inserter(changes), [](const FileEdit &edit) {
            return TextDocument::Change{.range = {.position = edit.start, .count = edit.count}, .text = edit.text};
        });
        text->replaceEach(changes, text->place().caret);
        m_hashes.insert(file, qHash(text->text().toUtf8()));
        return true;
    }
    // Not open: written as it was read (UTF-8), atomically.
    QFile current{file};
    if (!current.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray bytes{current.readAll()};
    current.close();
    if (qHash(bytes) != *expected) {
        return false;
    }
    const QByteArray fixed{applied(QString::fromUtf8(bytes), std::move(edits)).toUtf8()};
    QSaveFile saved{file};
    if (!saved.open(QIODevice::WriteOnly) || saved.write(fixed) != fixed.size() || !saved.commit()) {
        return false;
    }
    m_hashes.insert(file, qHash(fixed));
    return true;
}

} // namespace kode::lint
