#include "Linters.h"

#include "HostInstall.h"
#include "LanguageServers.h"
#include "LintProject.h"
#include "remote/Connection.h"
#include "remote/Files.h"
#include "remote/Host.h"
#include "remote/Hosts.h"
#include "remote/RemoteProcess.h"
#include "remote/Ssh.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QPointer>
#include <QPromise>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QUuid>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

// A host's projects: their linters found there, run there, their files read
// and written there (docs/FORMAT-AND-LINT.md, F11). A host's file is named
// by its URL (ssh://…), its path there given to the linters.
namespace kode::lint
{

namespace
{

// How the table's linters are installed on Linux, by the distribution's family.
struct LinuxInstall {
    QLatin1StringView name;
    lsp::LinuxPackages packages;
};

constexpr std::array linuxInstalls{
    LinuxInstall{
        .name = "clang-tidy"_L1,
        .packages =
            {.debian = "clang-tidy"_L1,
             .fedora = "clang-tools-extra"_L1,
             .arch = "clang"_L1,
             .suse = "clang-tools"_L1,
             .alpine = "clang-extra-tools"_L1,
             .any = {}},
    },
    LinuxInstall{
        .name = "qmllint"_L1,
        .packages =
            {.debian = "qt6-declarative-dev-tools qt6-declarative-dev"_L1,
             .fedora = "qt6-qtdeclarative-devel"_L1,
             .arch = "qt6-declarative"_L1,
             .suse = "qt6-declarative-tools"_L1,
             .alpine = "qt6-qtdeclarative-dev"_L1,
             .any = {}},
    },
    LinuxInstall{
        .name = "ruff"_L1,
        .packages =
            {.debian = {},
             .fedora = "ruff"_L1,
             .arch = "ruff"_L1,
             .suse = "python3-ruff"_L1,
             .alpine = "ruff"_L1,
             .any = "pipx install ruff"_L1},
    },
    LinuxInstall{
        .name = "eslint"_L1,
        .packages =
            {.debian = {}, .fedora = {}, .arch = {}, .suse = {}, .alpine = {}, .any = "npm install --save-dev eslint"_L1
            },
    },
    LinuxInstall{
        .name = "shellcheck"_L1,
        .packages =
            {.debian = "shellcheck"_L1,
             .fedora = "ShellCheck"_L1,
             .arch = "shellcheck"_L1,
             .suse = "ShellCheck"_L1,
             .alpine = "shellcheck"_L1,
             .any = {}},
    },
};

// Where distributions put Qt's tools (qmllint), after the user's folders.
constexpr std::array qtFolders{"/usr/lib/qt6/bin"_L1, "/usr/lib64/qt6/bin"_L1};

remote::Connection *connectionTo(const QString &destination)
{
    const remote::Host *const host{remote::Hosts::shared().host(destination)};
    return host != nullptr ? host->connection() : nullptr;
}

QString parentOf(const QString &path)
{
    const qsizetype slash{path.lastIndexOf(u'/')};
    return slash > 0 ? path.first(slash) : u"/"_s;
}

// The folders under `root` and root/build that may be its build folder: what to stat there.
QStringList buildCandidates(
    const QString &root,
    const std::expected<QList<remote::files::Entry>, remote::Error> &top,
    const std::expected<QList<remote::files::Entry>, remote::Error> &build
)
{
    QStringList candidates{root, root + u"/build"_s};
    for (const auto &[entries, parent] : {std::pair{&top, root}, std::pair{&build, root + u"/build"_s}}) {
        for (const remote::files::Entry &entry : entries->value_or(QList<remote::files::Entry>{})) {
            if (entry.isFolder() && entry.name != u".git"_s) {
                candidates.append(parent + u'/' + entry.name);
            }
        }
    }
    QStringList paths{root + u"/.gitmodules"_s};
    for (const QString &candidate : std::as_const(candidates)) {
        paths << candidate + u"/CMakeCache.txt"_s << candidate + u"/compile_commands.json"_s;
    }
    return paths;
}

// Every build folder stat-ed (a CMakeCache.txt or compile_commands.json there), and build/; not `root` itself.
QStringList buildFoldersIn(const QList<remote::files::Entry> &found, const QString &root)
{
    QStringList folders;
    for (const remote::files::Entry &entry : found) {
        const QString folder{parentOf(entry.name)};
        const bool build{entry.name.endsWith(u"/CMakeCache.txt"_s) || entry.name.endsWith(u"/compile_commands.json"_s)};
        if (entry.type != u"missing"_s && build && folder != root) {
            folders.append(folder);
        }
    }
    folders.append(root + u"/build"_s);
    folders.removeDuplicates();
    return folders;
}

// The folder holding the newest `name` stat-ed (empty: none).
QString newestWith(const QList<remote::files::Entry> &found, const QString &name)
{
    const remote::files::Entry *best{nullptr};
    for (const remote::files::Entry &entry : found) {
        const bool newer{best == nullptr || entry.version.seconds > best->version.seconds};
        if (entry.type != u"missing"_s && entry.name.endsWith(u'/' + name) && newer) {
            best = &entry;
        }
    }
    return best != nullptr ? parentOf(best->name) : QString{};
}

// The build's qmllint response files among `files` (relative to `build`).
QStringList responseFiles(const QString &build, const QStringList &files)
{
    QStringList responses;
    for (const QString &relative : files) {
        const QString name{relative.section(u'/', -1)};
        if (relative.contains(u".rcc/qmllint/"_s) && name.endsWith(u".rsp"_s) && !name.endsWith(u"_json.rsp"_s) &&
            !name.endsWith(u"_module.rsp"_s)) {
            responses.append(build + u'/' + relative);
        }
    }
    return responses;
}

// A host's file's output read: only that file's findings (the others' text
// is not here), named by its URL; a fix that changes another file is left out.
Parsed parseHost(
    Output output,
    const QByteArray &report,
    const QString &destination,
    const QString &file,
    const QString &name,
    const QByteArray &bytes
)
{
    Parsed parsed{parse(output, report, file, name, bytes)};
    const QString key{remote::ssh::fileUrl(destination, file).toString()};
    Parsed mapped;
    for (Finding &finding : parsed.findings) {
        if (finding.file != file) {
            continue;
        }
        finding.file = key;
        const bool here{std::ranges::all_of(finding.fix, [&file](const FileEdit &edit) { return edit.file == file; })};
        if (!here) {
            finding.fix.clear();
            finding.fixedLine = finding.lineText;
        }
        for (FileEdit &edit : finding.fix) {
            edit.file = key;
        }
        mapped.findings.append(std::move(finding));
    }
    mapped.hashes.insert(key, parsed.hashes.value(file));
    return mapped;
}

} // namespace

bool Linters::uses(const QList<Plan> &plans, Output output)
{
    return std::ranges::any_of(plans, [output](const Plan &plan) { return outputOf(plan.tool) == output; });
}

void Linters::searchOnHost(remote::Connection &connection, const QString &folder, const Search &search)
{
    const QPointer<Linters> self{this};
    const QPointer<remote::Connection> link{&connection};
    connection.request(
        u"search/files"_s,
        {{u"path"_s, folder}, {u"showHidden"_s, (search.flags & ShowHidden) != 0U}},
        [self, link, search](const remote::Connection::Result &result) {
            const auto channel{result ? static_cast<quint32>(result->toObject().value(u"channel"_s).toInteger()) : 0U};
            if (self == nullptr) {
                return;
            }
            if (link == nullptr || channel == 0U) {
                (self->*search.found)(search.key, search.generation, {});
                return;
            }
            // Taken now: the bytes follow the answer at once.
            link->receive(
                channel,
                [self, search, bytes = QByteArray{}](QByteArrayView piece, remote::ChannelEnd end) mutable {
                    if (end == remote::ChannelEnd::More) {
                        bytes.append(piece);
                        return;
                    }
                    if (self != nullptr) {
                        (self->*search.found)(
                            search.key,
                            search.generation,
                            QString::fromUtf8(bytes).split(u'\n', Qt::SkipEmptyParts)
                        );
                    }
                }
            );
        }
    );
}

QString Linters::fileKey(const QUrl &url)
{
    if (url.isLocalFile()) {
        return QFileInfo{url.toLocalFile()}.canonicalFilePath();
    }
    const QString destination{remote::ssh::destinationOf(url)};
    return url.scheme() == u"ssh"_s && !destination.isEmpty() && !url.path().isEmpty()
               ? remote::ssh::fileUrl(destination, QDir::cleanPath(url.path())).toString()
               : QString{};
}

Linters::Run::Run() = default;
Linters::Run::~Run() = default;

void Linters::detectOnHost(const QString &destination)
{
    m_hostFound.remove(destination);
    detectHost(destination, {});
}

void Linters::copyHostInstallCommand(qint32 index) const
{
    if (index >= 0 && index < m_hostTools.size()) {
        QGuiApplication::clipboard()->setText(m_hostTools.at(index).toMap().value(u"install"_s).toString());
    }
}

void Linters::detectHost(const QString &destination, std::function<void()> then)
{
    if (m_hostFound.contains(destination)) {
        if (then) {
            then();
        }
        return;
    }
    const bool asking{m_hostWaiting.contains(destination)};
    m_hostWaiting[destination].append(std::move(then));
    if (asking) {
        return;
    }
    remote::Host *const host{remote::Hosts::shared().host(destination)};
    if (host == nullptr) {
        hostToolsFound(destination, {}, {});
        return;
    }
    QStringList names;
    std::ranges::transform(toolTable, std::back_inserter(names), [](const Tool &tool) { return QString{tool.name}; });
    for (const QVariant &item : std::as_const(m_customLinters)) {
        const QString program{QProcess::splitCommand(item.toMap().value(u"command"_s).toString()).value(0)};
        if (!program.isEmpty() && !program.contains(u'/')) {
            names.append(program);
        }
    }
    QStringList folders{m_servers->hostFolders().value(destination).toStringList()};
    std::ranges::transform(qtFolders, std::back_inserter(folders), [](QLatin1StringView folder) {
        return QString{folder};
    });
    const QPointer<Linters> self{this};
    host->whenOnline(this, [self, destination, names, folders](auto connection) {
        if (self == nullptr) {
            return;
        }
        if (!connection) {
            self->hostToolsFound(destination, {}, {});
            return;
        }
        connection->get().request(
            u"process/which"_s,
            {{u"names"_s, QJsonArray::fromStringList(names)}, {u"folders"_s, QJsonArray::fromStringList(folders)}},
            [self, destination](const remote::Connection::Result &which) {
                if (self != nullptr) {
                    self->readOsRelease(
                        destination,
                        which ? which->toObject().value(u"found"_s).toObject() : QJsonObject{}
                    );
                }
            }
        );
    });
}

void Linters::readOsRelease(const QString &destination, const QJsonObject &found)
{
    const remote::Host *const host{remote::Hosts::shared().host(destination)};
    remote::Connection *const connection{host != nullptr ? host->connection() : nullptr};
    if (connection == nullptr || host->os() != u"linux"_s) {
        hostToolsFound(destination, found, {});
        return;
    }
    const QPointer<Linters> self{this};
    // Which distribution, for its install commands: a missing file tells nothing.
    remote::files::read(*connection, u"/etc/os-release"_s, [self, destination, found](auto read) {
        if (self != nullptr) {
            self->hostToolsFound(destination, found, read ? QByteArrayView{read->bytes} : QByteArrayView{});
        }
    });
}

void Linters::hostToolsFound(const QString &destination, const QJsonObject &found, QByteArrayView osRelease)
{
    const remote::Host *const host{remote::Hosts::shared().host(destination)};
    const bool mac{host != nullptr && host->os() == u"darwin"_s};
    const QString machine{host != nullptr ? host->arch() : QString{}};
    const lsp::Distro distro{lsp::distroOf(osRelease)};
    QHash<QString, QString> paths;
    for (auto entry{found.begin()}; entry != found.end(); ++entry) {
        paths.insert(entry.key(), entry.value().toString());
    }
    m_hostToolsDestination = destination;
    m_hostTools.clear();
    for (const Tool &tool : toolTable) {
        const auto linux{std::ranges::find_if(linuxInstalls, [&tool](const LinuxInstall &item) {
            return item.name == tool.name;
        })};
        m_hostTools.append(QVariantMap{
            {u"name"_s, QString{tool.name}},
            {u"languages"_s, QString{tool.languages}},
            {u"path"_s, paths.value(QString{tool.name})},
            {u"install"_s,
             mac                            ? QString{tool.install}
             : linux != linuxInstalls.end() ? lsp::installCommand(linux->packages, distro, machine)
                                            : QString{}},
            {u"note"_s, QString{tool.note}},
        });
    }
    // Known only once asked (else asked again next time).
    if (host != nullptr && host->connection() != nullptr) {
        m_hostFound.insert(destination, paths);
    }
    emit hostToolsChanged();
    const QList<std::function<void()>> waiting{m_hostWaiting.take(destination)};
    for (const std::function<void()> &then : waiting) {
        if (then) {
            then();
        }
    }
}

std::unique_ptr<Linters::Run>
Linters::launchOnHost(Job job, Plan plan, const QString &compileDatabase, const QString &destination)
{
    remote::Host *const host{remote::Hosts::shared().host(destination)};
    if (host == nullptr || host->connection() == nullptr) {
        return nullptr;
    }
    auto run{std::make_unique<Run>()};
    if (outputOf(plan.tool) == Output::ClangTidy) {
        run->remoteTemp = u"/tmp/kode-lint-%1.yaml"_s.arg(QUuid::createUuid().toString(QUuid::Id128));
    }
    QStringList arguments{argumentsFor(plan, job, compileDatabase, run->remoteTemp)};
    // This Mac's SDK is not the host's.
    arguments.removeIf([](const QString &argument) { return argument.startsWith(u"--extra-arg=-isysroot"_s); });
    run->remote = std::make_unique<remote::RemoteProcess>(*host, plan.program, arguments, parentOf(job.file));
    run->job = std::move(job);
    run->plan = std::move(plan);
    run->destination = destination;
    return run;
}

void Linters::readHostOutput(std::unique_ptr<Run> done, const std::function<void(Parsed)> &then)
{
    const QString destination{done->destination};
    const QString file{done->job.file};
    const QString name{done->plan.name};
    const auto kind{static_cast<qint64>(outputOf(done->plan.tool))};
    const QString temp{done->remoteTemp};
    const QByteArray report{std::move(done->output)};
    if (done->remote != nullptr) {
        done->remote->disconnect(this);
        done->remote.release()->deleteLater();
    }
    done.reset();
    remote::Connection *const connection{connectionTo(destination)};
    if (connection == nullptr) {
        then(Parsed{});
        return;
    }
    const QPointer<Linters> self{this};
    const QPointer<remote::Connection> link{connection};
    // The file as the linter read it: its findings' positions, its hash.
    const auto readFile{[self, link, destination, file, name, kind, then](const QByteArray &output) {
        if (self == nullptr) {
            return;
        }
        if (link == nullptr) {
            then(Parsed{});
            return;
        }
        remote::files::read(*link, file, [self, destination, file, name, kind, then, output](auto read) {
            if (self == nullptr) {
                return;
            }
            if (!read) {
                then(Parsed{});
                return;
            }
            QPromise<Parsed> promise;
            QFuture<Parsed> future{promise.future()};
            QThreadPool::globalInstance()->start(
                [promise = std::move(promise), output, destination, file, name, kind, bytes = read->bytes]() mutable {
                    promise.start();
                    promise.addResult(parseHost(static_cast<Output>(kind), output, destination, file, name, bytes));
                    promise.finish();
                }
            );
            future.then(self.data(), then);
        });
    }};
    if (temp.isEmpty()) {
        readFile(report);
        return;
    }
    // clang-tidy's fixes, written there; then gone.
    remote::files::read(*connection, temp, [link, temp, readFile](auto yaml) {
        if (link != nullptr) {
            link->request(u"fs/remove"_s, {{u"path"_s, temp}}, [](const remote::Connection::Result &) {});
        }
        readFile(yaml ? yaml->bytes : QByteArray{});
    });
}

bool Linters::analyzeOnHost(const QUrl &folder)
{
    const QString destination{remote::ssh::destinationOf(folder)};
    const QString root{fileKey(folder)};
    if (root.isEmpty()) {
        return false;
    }
    m_root = root;
    m_destination = destination;
    m_build.clear();
    m_compileDatabase.clear();
    m_plans.clear();
    m_notes.clear();
    m_done = 0;
    m_total = 0;
    forget(root);
    m_flags |= Listing;
    emit progressChanged();
    const quint64 generation{m_generation};
    detectHost(destination, [this, generation, root] {
        if (generation == m_generation) {
            readHostContext(root, [this, generation, root] { listOnHost(generation, root); });
        }
    });
    return true;
}

void Linters::listOnHost(quint64 generation, const QString &key)
{
    if (generation != m_generation) {
        return;
    }
    const Context context{m_contexts.value(key)};
    m_plans = context.plans;
    m_compileDatabase = context.compileDatabase;
    m_build = context.build.isEmpty() ? QString{} : remote::ssh::fileUrl(context.destination, context.build).toString();
    m_notes.append(context.notes);
    remote::Connection *const connection{connectionTo(context.destination)};
    if (connection == nullptr) {
        m_notes.append(tr("The host disconnected: analyze again once it is back"));
        listed(generation, {});
        return;
    }
    if (m_plans.isEmpty()) {
        m_notes.append(tr("No linter found on the host for this project's languages (Settings > Remote)"));
        listed(generation, {});
        return;
    }
    searchOnHost(
        *connection,
        QUrl{key}.path(),
        {.key = key, .found = &Linters::hostProjectListed, .generation = generation, .flags = 0U}
    );
}

void Linters::hostProjectListed(const QString &key, quint64 generation, const QStringList &files)
{
    if (generation != m_generation) {
        return;
    }
    const QString root{QUrl{key}.path()};
    const Context &context{m_contexts[key]};
    QList<Job> jobs;
    for (const QString &relative : files) {
        const QString path{root + u'/' + relative};
        if (std::ranges::any_of(context.skipped, [&path](const QString &folder) { return under(path, folder); })) {
            continue;
        }
        const QString name{relative.section(u'/', -1)};
        const auto plan{std::ranges::find_if(context.plans, [&context, &path, &name](const Plan &each) {
            return outputOf(each.tool) == Output::ClangTidy ? context.database.contains(path)
                                                            : matches(name, each.patterns);
        })};
        if (plan == context.plans.cend()) {
            continue;
        }
        jobs.append({
            .file = path,
            .options = outputOf(plan->tool) == Output::Qmllint ? context.qml.byFile.value(path, context.qml.others)
                                                               : QStringList{},
            .plan = plan - context.plans.cbegin(),
        });
    }
    listed(generation, std::move(jobs));
}

void Linters::lintOnHost(const QUrl &file)
{
    const QString destination{remote::ssh::destinationOf(file)};
    const QString path{file.path()};
    if (destination.isEmpty() || path.isEmpty()) {
        return;
    }
    const QPointer<Linters> self{this};
    detectHost(destination, [self, destination, path] {
        remote::Connection *const connection{connectionTo(destination)};
        if (self == nullptr || connection == nullptr) {
            return;
        }
        // Its project: the nearest folder with a .git, else its own.
        QStringList gits;
        for (QString folder{parentOf(path)};; folder = parentOf(folder)) {
            gits.append(folder == u"/"_s ? u"/.git"_s : folder + u"/.git"_s);
            if (folder == u"/"_s) {
                break;
            }
        }
        remote::files::stat(*connection, gits, [self, destination, path](auto entries) {
            if (self == nullptr) {
                return;
            }
            const QList<remote::files::Entry> found{entries.value_or(QList<remote::files::Entry>{})};
            const auto git{std::ranges::find_if(found, [](const remote::files::Entry &entry) {
                return entry.type != u"missing"_s;
            })};
            const QString folder{git != found.cend() ? parentOf(git->name) : parentOf(path)};
            const QString root{remote::ssh::fileUrl(destination, folder).toString()};
            self->readHostContext(root, [self, root, path] {
                if (self != nullptr) {
                    self->startFile(root, path);
                }
            });
        });
    });
}

void Linters::readHostContext(const QString &key, std::function<void()> then)
{
    auto context{m_contexts.find(key)};
    if (context != m_contexts.end() && (context->flags & ContextRead) != 0U) {
        then();
        return;
    }
    m_contextWaiting[key].append(std::move(then));
    if (context != m_contexts.end() && (context->flags & ContextReading) != 0U) {
        return;
    }
    const QUrl url{key};
    if (context == m_contexts.end()) {
        context = m_contexts.insert(key, Context{});
    }
    context->flags = ContextReading;
    context->destination = remote::ssh::destinationOf(url);
    remote::Connection *const connection{connectionTo(context->destination)};
    if (connection == nullptr) {
        hostContextDone(key);
        return;
    }
    const QString root{url.path()};
    const QPointer<Linters> self{this};
    const QPointer<remote::Connection> link{connection};
    // The build folder: the project's own, build/, or one in either; then which hold what.
    remote::files::list(*connection, root, [self, link, key, root](auto top) {
        if (self == nullptr || link == nullptr) {
            return;
        }
        remote::files::list(*link, root + u"/build"_s, [self, link, key, root, top](auto build) {
            if (self == nullptr || link == nullptr) {
                return;
            }
            remote::files::stat(*link, buildCandidates(root, top, build), [self, key](auto entries) {
                if (self != nullptr) {
                    self->hostContextRead(key, entries.value_or(QList<remote::files::Entry>{}));
                }
            });
        });
    });
}

void Linters::hostContextRead(const QString &key, const QList<remote::files::Entry> &found)
{
    const auto context{m_contexts.find(key)};
    remote::Connection *const connection{context != m_contexts.end() ? connectionTo(context->destination) : nullptr};
    if (connection == nullptr) {
        hostContextDone(key);
        return;
    }
    const QString root{QUrl{key}.path()};
    const QString chosen{m_servers->buildFolderFor(QUrl{key})};
    context->build = chosen.isEmpty() ? newestWith(found, u"CMakeCache.txt"_s) : chosen;
    context->compileDatabase = chosen.isEmpty() ? newestWith(found, u"compile_commands.json"_s) : chosen;
    context->plans = plans(root, context->compileDatabase, context->notes, context->destination);
    context->skipped.append(buildFoldersIn(found, root));
    const bool submodules{std::ranges::any_of(found, [&root](const remote::files::Entry &entry) {
        return entry.name == root + u"/.gitmodules"_s && entry.type != u"missing"_s;
    })};
    if (!submodules) {
        readHostDatabase(key);
        return;
    }
    // First the git submodules, left out.
    const QPointer<Linters> self{this};
    remote::files::read(*connection, root + u"/.gitmodules"_s, [self, key, root](auto read) {
        if (self == nullptr) {
            return;
        }
        const auto context{self->m_contexts.find(key)};
        if (context != self->m_contexts.end() && read) {
            context->skipped.append(submodulesIn(read->bytes, root));
        }
        self->readHostDatabase(key);
    });
}

void Linters::readHostDatabase(const QString &key)
{
    const auto context{m_contexts.find(key)};
    remote::Connection *const connection{context != m_contexts.end() ? connectionTo(context->destination) : nullptr};
    if (connection == nullptr || context->compileDatabase.isEmpty() || !uses(context->plans, Output::ClangTidy)) {
        findHostQml(key);
        return;
    }
    const QPointer<Linters> self{this};
    const QString root{QUrl{key}.path()};
    remote::files::read(
        *connection,
        context->compileDatabase + u"/compile_commands.json"_s,
        [self, key, root](auto read) {
            if (self == nullptr) {
                return;
            }
            const auto context{self->m_contexts.find(key)};
            if (context != self->m_contexts.end() && read) {
                const QStringList files{databaseFilesIn(read->bytes, root, context->skipped, false)};
                context->database = QSet<QString>{files.cbegin(), files.cend()};
            }
            self->findHostQml(key);
        }
    );
}

void Linters::findHostQml(const QString &key)
{
    const auto context{m_contexts.find(key)};
    remote::Connection *const connection{context != m_contexts.end() ? connectionTo(context->destination) : nullptr};
    if (connection == nullptr || context->build.isEmpty() || !uses(context->plans, Output::Qmllint)) {
        hostContextDone(key);
        return;
    }
    // The build's response files, as all_qmllint runs qmllint.
    searchOnHost(
        *connection,
        context->build,
        {.key = key, .found = &Linters::hostResponsesFound, .generation = 0U, .flags = ShowHidden}
    );
}

void Linters::hostResponsesFound(const QString &key, quint64 /*generation*/, const QStringList &files)
{
    const QString build{m_contexts.value(key).build};
    readHostQml(key, responseFiles(build, files), QmllintOptions{.byFile = {}, .others = {u"-I"_s, build}});
}

void Linters::readHostQml(const QString &key, QStringList responses, QmllintOptions qml)
{
    const auto context{m_contexts.find(key)};
    remote::Connection *const connection{context != m_contexts.end() ? connectionTo(context->destination) : nullptr};
    if (connection == nullptr || responses.isEmpty()) {
        if (context != m_contexts.end()) {
            context->qml = std::move(qml);
        }
        hostContextDone(key);
        return;
    }
    const QString response{responses.takeFirst()};
    const QPointer<Linters> self{this};
    remote::files::read(*connection, response, [self, key, responses, qml](auto read) mutable {
        if (self == nullptr) {
            return;
        }
        if (read) {
            const QmllintModule module{qmllintModule(read->bytes)};
            for (const QString &file : module.files) {
                qml.byFile.insert(file, module.options);
            }
            for (qsizetype index{0}; index + 1 < module.options.size(); ++index) {
                const QString &path{module.options.at(index + 1)};
                if (module.options.at(index) == u"-I"_s && !qml.others.contains(path)) {
                    qml.others << u"-I"_s << path;
                }
            }
        }
        self->readHostQml(key, std::move(responses), std::move(qml));
    });
}

void Linters::hostContextDone(const QString &key)
{
    const auto context{m_contexts.find(key)};
    if (context != m_contexts.end()) {
        // Read without its host (the connection went meanwhile): read again next time.
        if (connectionTo(context->destination) == nullptr) {
            m_contexts.erase(context);
        } else {
            context->flags = ContextRead;
        }
    }
    const QList<std::function<void()>> waiting{m_contextWaiting.take(key)};
    for (const std::function<void()> &then : waiting) {
        then();
    }
}

void Linters::applyOnHost(const QString &file, const QList<FileEdit> &edits)
{
    const QUrl url{file};
    remote::Connection *const connection{connectionTo(remote::ssh::destinationOf(url))};
    const auto expected{m_hashes.constFind(file)};
    if (connection == nullptr || expected == m_hashes.cend()) {
        m_notes.append(tr("%1 was not fixed: its host is not connected").arg(url.path()));
        emit progressChanged();
        return;
    }
    const QPointer<Linters> self{this};
    const QPointer<remote::Connection> link{connection};
    const QString path{url.path()};
    remote::files::read(*connection, path, [self, link, file, path, edits, hash = *expected](auto read) {
        if (self == nullptr) {
            return;
        }
        const SourceText source{read ? sourceText(read->bytes) : SourceText{}};
        if (link == nullptr || !read || qHash(source.text.toUtf8()) != hash) {
            self->m_notes.append(tr("%1 was not fixed: it changed since the analysis").arg(path));
            emit self->progressChanged();
            return;
        }
        const QString text{applied(source.text, edits)};
        const std::optional<QByteArray> fixed{sourceBytes(text, source)};
        if (!fixed) {
            self->m_notes.append(tr("%1 was not fixed: its encoding cannot hold the fix").arg(path));
            emit self->progressChanged();
            return;
        }
        // Written over the version read, and only that one.
        remote::files::write(
            *link,
            path,
            *fixed,
            read->version,
            false,
            [self, file, path, hash = qHash(text.toUtf8())](auto written) {
                if (self == nullptr) {
                    return;
                }
                if (!written) {
                    self->m_notes.append(tr("%1 was not fixed: it could not be written").arg(path));
                    emit self->progressChanged();
                    return;
                }
                self->m_hashes.insert(file, hash);
            }
        );
    });
}

} // namespace kode::lint
