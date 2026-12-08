#include "Linters.h"

#include "LintProject.h"
#include "remote/RemoteProcess.h"
#include "remote/Ssh.h"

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

// A linter stopped after this long on one file.
constexpr qint32 fileTimeoutMs{300000};
// Findings told to the list at most this often while they arrive.
constexpr qint32 changedDelayMs{250};
// A project this large is linted this far.
constexpr qsizetype mostFiles{200000};
// Runs at a time on a host: they share its connection.
constexpr std::size_t hostRuns{4};

// Looked for after the search path: Xcode's tools, Homebrew's LLVM (not on PATH: keg-only).
constexpr std::array extraFolders{
    "/opt/homebrew/opt/llvm/bin"_L1,
    "/usr/local/opt/llvm/bin"_L1,
    "/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin"_L1,
};

// Every build folder of `root` (not linted: generated code): build/, and those under `root` or build/
// holding a CMakeCache.txt or compile_commands.json; not `root` itself (a build in the sources).
QStringList buildFolders(const QString &root)
{
    QStringList folders;
    const QString build{root + u"/build"_s};
    if (QFileInfo{build}.isDir()) {
        folders.append(QFileInfo{build}.canonicalFilePath());
    }
    for (const QString &parent : {root, build}) {
        for (const QFileInfo &folder : QDir{parent}.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString path{folder.filePath()};
            if (QFileInfo::exists(path + u"/CMakeCache.txt"_s) ||
                QFileInfo::exists(path + u"/compile_commands.json"_s)) {
                folders.append(folder.canonicalFilePath());
            }
        }
    }
    folders.removeDuplicates();
    return folders;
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

// The build folder a plugin chose (`chosen`) when it holds `name`, else the newest.
QString buildFolderWith(const QString &chosen, const QString &root, const QString &name)
{
    if (!chosen.isEmpty() && QFileInfo::exists(chosen + u'/' + name)) {
        return chosen;
    }
    return buildFolderWith(root, name);
}

// Folders of what is built or fetched, not written (as ⌘K's).
// The project's git submodules (its .gitmodules' paths): others' code, not linted.
QStringList submodules(const QString &root)
{
    QFile file{root + u"/.gitmodules"_s};
    return file.open(QIODevice::ReadOnly) ? submodulesIn(file.readAll(), root) : QStringList{};
}

// The sources of the compilation database in `database` under `root` (not in `skipped`).
QStringList databaseFiles(const QString &database, const QString &root, const QStringList &skipped)
{
    QFile file{database + u"/compile_commands.json"_s};
    return file.open(QIODevice::ReadOnly) ? databaseFilesIn(file.readAll(), root, skipped, true) : QStringList{};
}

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
    skipped.append(buildFolders(root));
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
    // A host's servers looked for (Settings > Remote): its linters too.
    connect(&servers, &lsp::LanguageServers::hostServersChanged, this, [this] {
        if (!m_servers->detectingOnHost() && !m_servers->hostServersDestination().isEmpty()) {
            detectOnHost(m_servers->hostServersDestination());
        }
    });
    // Each project's build folder read again (a plugin chose another).
    connect(&servers, &lsp::LanguageServers::buildFolderChanged, this, [this] { m_contexts.clear(); });
    m_changed.setSingleShot(true);
    m_changed.setInterval(changedDelayMs);
    connect(&m_changed, &QTimer::timeout, this, &Linters::findingsChanged);
    detect();
}

Linters::~Linters()
{
    for (const auto *const runs : {&m_running, &m_files}) {
        for (const std::unique_ptr<Run> &run : *runs) {
            if (run->process == nullptr) {
                continue;
            }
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
    // A host's are looked for again as they are needed.
    m_hostFound.clear();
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
        m_customFound.append(resolvedTool(item, searched));
    }
    m_pluginFound.clear();
    for (const QVariant &item : std::as_const(m_pluginLinters)) {
        m_pluginFound.append(resolvedTool(item, searched));
    }
    emit toolsChanged();
}

QVariantMap Linters::resolvedTool(const QVariant &item, const QStringList &searched) const
{
    QVariantMap custom{item.toMap()};
    const QStringList line{QProcess::splitCommand(custom.value(u"command"_s).toString())};
    QString program{line.value(0)};
    if (program.startsWith(u'~')) {
        program = QDir::homePath() + program.sliced(1);
    }
    custom.insert(
        u"path"_s,
        program.contains(u'/') ? (QFileInfo{program}.isExecutable() ? program : QString{})
                               : QStandardPaths::findExecutable(program, searched)
    );
    return custom;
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

void Linters::setPluginLinters(const QVariantList &linters)
{
    if (linters == m_pluginLinters) {
        return;
    }
    m_pluginLinters = linters;
    detect();
}

void Linters::copyInstallCommand(qint32 index)
{
    if (index >= 0 && index < static_cast<qint32>(toolTable.size())) {
        QGuiApplication::clipboard()->setText(QString{toolTable.at(static_cast<std::size_t>(index)).install});
    }
}

QList<Linters::Plan>
Linters::plans(const QString &root, const QString &compileDatabase, QStringList &notes, const QString &destination)
    const
{
    // Where each program is: here, or as found on the host (a typed path as it is).
    const QHash<QString, QString> &found{destination.isEmpty() ? m_found : m_hostFound[destination]};
    const auto customPath{[&destination, &found](const QVariantMap &custom, const QString &program) {
        if (destination.isEmpty()) {
            return custom.value(u"path"_s).toString();
        }
        return program.contains(u'/') ? program : found.value(program);
    }};
    QList<Plan> plans;
    QStringList customSyntaxes;
    // The user's own first, then the plugins'. Not braces: they would pick the
    // initializer-list constructor and wrap the whole list as one QVariant.
    const QVariantList contributed = m_customFound + m_pluginFound;
    for (const QVariant &item : std::as_const(contributed)) {
        const QVariantMap custom{item.toMap()};
        const QString syntax{custom.value(u"syntax"_s).toString()};
        QStringList line{QProcess::splitCommand(custom.value(u"command"_s).toString())};
        const QString path{customPath(custom, line.value(0))};
        if (path.isEmpty() || line.isEmpty()) {
            notes.append(tr("%1: “%2” was not found").arg(syntax, line.value(0)));
            continue;
        }
        customSyntaxes.append(syntax);
        line.removeFirst();
        plans.append({
            .name = path.section(u'/', -1),
            .program = path,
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
        // The project's own first (here; a host's is on its search path).
        const QString local{
            tool.local.isEmpty() || !destination.isEmpty() ? QString{} : QDir{root}.filePath(QString{tool.local})
        };
        const QString program{
            !local.isEmpty() && QFileInfo{local}.isExecutable() ? local : found.value(QString{tool.name})
        };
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

void Linters::clear()
{
    stop();
    if (!m_root.isEmpty()) {
        forget(m_root);
    }
    m_root.clear();
    m_build.clear();
    m_compileDatabase.clear();
    m_plans.clear();
    m_notes.clear();
    m_done = 0;
    m_total = 0;
    m_findings.squeeze();
    m_seen.squeeze();
    m_hashes.squeeze();
    emit progressChanged();
}

void Linters::forget(const QString &root)
{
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
    emit findingsChanged();
    if (!cleared.isEmpty()) {
        emit filesLinted(cleared);
    }
}

bool Linters::analyze(const QUrl &folder)
{
    stop();
    if (folder.scheme() == u"ssh"_s) {
        return analyzeOnHost(folder);
    }
    m_destination.clear();
    const QString root{QFileInfo{folder.toLocalFile()}.canonicalFilePath()};
    if (!folder.isLocalFile() || root.isEmpty() || !QFileInfo{root}.isDir()) {
        return false;
    }
    m_root = root;
    m_notes.clear();
    m_done = 0;
    m_total = 0;
    const QString chosen{m_servers->buildFolderFor(QUrl::fromLocalFile(root))};
    m_build = QFileInfo{buildFolderWith(chosen, root, u"CMakeCache.txt"_s)}.canonicalFilePath();
    m_compileDatabase = QFileInfo{buildFolderWith(chosen, root, u"compile_commands.json"_s)}.canonicalFilePath();
    m_plans = plans(root, m_compileDatabase, m_notes);
    forget(root);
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
        // A host's stops as it goes.
        if (run->process != nullptr) {
            run->process->disconnect(this);
            run->process->kill();
            run->process->waitForFinished(100);
        }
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
    // A host's runs share its connection: a few at a time.
    const auto most{
        m_destination.isEmpty() ? static_cast<std::size_t>(std::max(1, QThread::idealThreadCount())) : hostRuns
    };
    while (m_running.size() < most && !m_queue.isEmpty()) {
        Job job{m_queue.takeFirst()};
        const Plan plan{m_plans.at(job.plan)};
        std::unique_ptr<Run> run;
        if (m_destination.isEmpty()) {
            run = launch(std::move(job), plan, m_compileDatabase);
        } else {
            run = launchOnHost(std::move(job), plan, m_compileDatabase, m_destination);
        }
        if (run == nullptr) {
            fileDone();
            continue;
        }
        if (!m_destination.isEmpty()) {
            run->destination = m_destination;
        }
        Run *const started{run.get()};
        const quint64 generation{m_generation};
        m_running.push_back(std::move(run));
        start(*started, [this, started, generation] { finished(started, generation); });
    }
}

void Linters::start(Run &run, std::function<void()> done)
{
    if (run.remote != nullptr) {
        connect(run.remote.get(), &remote::RemoteProcess::output, this, [&run](const QByteArray &bytes) {
            run.output.append(bytes);
        });
        connect(run.remote.get(), &remote::RemoteProcess::finished, this, std::move(done));
        run.remote->closeInput();
        return;
    }
    QProcess &process{*run.process};
    connect(&process, &QProcess::finished, this, done);
    connect(&process, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            done();
        }
    });
    process.start();
    process.closeWriteChannel();
}

void Linters::readOutput(std::unique_ptr<Run> done, QStringList *notes, std::function<void(Parsed)> then)
{
    if (done->remote != nullptr) {
        readHostOutput(std::move(done), std::move(then));
        return;
    }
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
    future.then(this, std::move(then));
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
    ++m_parsing;
    readOutput(std::move(done), &m_notes, [this, generation](Parsed result) { parsed(generation, std::move(result)); });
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
        const QString file{onHost(finding.file) ? finding.file : QDir::cleanPath(finding.file)};
        if (!under(file, m_root) || under(file, m_build)) {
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
        const bool raw{std::ranges::any_of(findingsOf.value(file.key()), [this](qsizetype index) {
            return m_findings.at(index).source == u"clang-tidy"_s;
        })};
        const bool ok{applyToFile(file.key(), *file, raw)};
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
    if (onHost(file)) {
        if (lintFiles()) {
            lintOnHost(QUrl{file});
        }
        return;
    }
    const QString path{QFileInfo{file}.canonicalFilePath()};
    if (!lintFiles() || path.isEmpty()) {
        return;
    }
    const QString root{projectOf(path)};
    auto context{m_contexts.find(root)};
    if (context == m_contexts.end()) {
        Context made;
        const QString chosen{m_servers->buildFolderFor(QUrl::fromLocalFile(root))};
        made.build = QFileInfo{buildFolderWith(chosen, root, u"CMakeCache.txt"_s)}.canonicalFilePath();
        made.compileDatabase = QFileInfo{buildFolderWith(chosen, root, u"compile_commands.json"_s)}.canonicalFilePath();
        QStringList notes;
        made.plans = plans(root, made.compileDatabase, notes);
        made.skipped = submodules(root);
        made.skipped.append(buildFolders(root));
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
        if (outputOf(each.tool) == Output::ClangTidy) {
            return context.database.contains(file) || (!context.database.isEmpty() && isHeader(name));
        }
        return matches(name, each.patterns);
    })};
    if (plan == context.plans.cend()) {
        return;
    }
    // A run on its older text gives way.
    const auto older{std::ranges::find_if(m_files, [&file](const std::unique_ptr<Run> &run) {
        return run->job.file == file;
    })};
    if (older != m_files.end()) {
        if ((*older)->process != nullptr) {
            (*older)->process->disconnect(this);
            (*older)->process->kill();
            (*older)->process.release()->deleteLater();
        }
        // A host's stops as it goes.
        m_files.erase(older);
    }
    Job job{
        .file = file,
        .options = outputOf(plan->tool) == Output::Qmllint ? context.qml.byFile.value(file, context.qml.others)
                                                           : QStringList{},
        .plan = 0,
    };
    std::unique_ptr<Run> run;
    if (context.destination.isEmpty()) {
        run = launch(std::move(job), *plan, context.compileDatabase);
    } else {
        run = launchOnHost(std::move(job), *plan, context.compileDatabase, context.destination);
    }
    if (run == nullptr) {
        return;
    }
    run->root = root;
    run->destination = context.destination;
    Run *const started{run.get()};
    m_files.push_back(std::move(run));
    start(*started, [this, started] { runFinished(started); });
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
    // Named as its findings are: a host's file by its URL.
    const QString file{
        done->destination.isEmpty() ? done->job.file
                                    : remote::ssh::fileUrl(done->destination, done->job.file).toString()
    };
    readOutput(std::move(done), nullptr, [this, file](Parsed result) { fileParsed(file, std::move(result)); });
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

QList<TextDocument::Lines> Linters::linesIn(QStringView text, const QList<FileEdit> &made)
{
    QList<TextDocument::Lines> lines;
    lines.reserve(made.size());
    qsizetype shift{0};
    qsizetype scanned{0};
    qsizetype line{0};
    const auto lineAt{[&text, &scanned, &line](qsizetype position) {
        position = std::clamp(position, scanned, text.size());
        line += text.sliced(scanned, position - scanned).count(u'\n');
        scanned = position;
        return line;
    }};
    for (const FileEdit &edit : made) {
        const qsizetype start{edit.start + shift};
        shift += edit.text.size() - edit.count;
        const qsizetype first{lineAt(start)};
        lines.append({.first = first, .last = lineAt(start + std::max<qsizetype>(edit.text.size() - 1, 0))});
    }
    return lines;
}

bool Linters::applyToFile(const QString &file, QList<FileEdit> edits, bool raw)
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
        if (raw) {
            emit fixedInDocument(document, text->linesOf(changes));
        }
        return true;
    }
    if (onHost(file)) {
        applyOnHost(file, edits);
        return true;
    }
    // Not open: written as it was read (UTF-8, its line ends and byte order mark), atomically.
    QFile current{file};
    if (!current.open(QIODevice::ReadOnly)) {
        return false;
    }
    const SourceText source{sourceText(current.readAll())};
    current.close();
    if (qHash(source.text.toUtf8()) != *expected) {
        return false;
    }
    const QString text{applied(source.text, edits)};
    const std::optional<QByteArray> fixed{sourceBytes(text, source)};
    QSaveFile saved{file};
    if (!fixed || !saved.open(QIODevice::WriteOnly) || saved.write(*fixed) != fixed->size() || !saved.commit()) {
        return false;
    }
    m_hashes.insert(file, qHash(text.toUtf8()));
    if (raw) {
        emit fixedOnDisk(file, linesIn(text, edits));
    }
    return true;
}

} // namespace kode::lint
