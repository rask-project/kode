#pragma once

#include "LintOutput.h"
#include "LintProject.h"
#include "TextDocument.h"

#include <QFuture>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QTemporaryDir;

namespace kode
{

class Document;

namespace remote
{
class RemoteProcess;
class Connection;
namespace files
{
struct Entry;
} // namespace files
} // namespace remote

namespace lsp
{
class LanguageServers;
} // namespace lsp

namespace lint
{

// qmllint's options for each QML file of the build's modules (as
// `all_qmllint` runs them); for any other, the build's and every module's
// import paths.
struct QmllintOptions {
    QHash<QString, QStringList> byFile;
    QStringList others;
};

// Each language's linter (clang-tidy, qmllint, ruff, shellcheck), run over
// a project's files: a table found on the language servers' search path,
// the user's own replacing it for their syntax. Analyze Project runs them,
// several files at a time, into findings with their fixes; apply() makes
// fixes in open documents (one undo step each) and in files on disk. A
// host's projects (ssh:// folders) the same way, there (`LintersHost.cpp`):
// their files named by their URLs, the rest by their paths here.
class Linters : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by OpenDocuments")
    // Each linter of the table: {name, languages, path (empty: not found),
    // install (empty: `note` says how)}.
    Q_PROPERTY(QVariantList tools READ tools NOTIFY toolsChanged)
    // The user's: each {syntax, command}; `custom` with each one's `path` found.
    Q_PROPERTY(QVariantList customLinters READ customLinters WRITE setCustomLinters NOTIFY customLintersChanged)
    Q_PROPERTY(QVariantList custom READ custom NOTIFY toolsChanged)
    // The linters the plugins contribute (their manifests, docs/PLUGINS.md section 6),
    // taken after the user's: each {syntax, command} with `path` found.
    Q_PROPERTY(QVariantList pluginLinters READ pluginLinters NOTIFY toolsChanged)
    // The analysis: its folder, whether it runs, files done of all.
    Q_PROPERTY(QUrl folder READ folder NOTIFY progressChanged)
    Q_PROPERTY(bool analyzing READ analyzing NOTIFY progressChanged)
    Q_PROPERTY(qint32 filesDone READ filesDone NOTIFY progressChanged)
    Q_PROPERTY(qint32 filesTotal READ filesTotal NOTIFY progressChanged)
    // What it could not do (a linter without a build folder, one that failed).
    Q_PROPERTY(QStringList notes READ notes NOTIFY progressChanged)
    // Each file linted alone as it opens and as it is saved.
    Q_PROPERTY(bool lintFiles READ lintFiles WRITE setLintFiles NOTIFY lintFilesChanged)
    // What detectOnHost() found last, on `hostToolsDestination`: `tools`' shape,
    // `install` for that host's system.
    Q_PROPERTY(QString hostToolsDestination READ hostToolsDestination NOTIFY hostToolsChanged)
    Q_PROPERTY(QVariantList hostTools READ hostTools NOTIFY hostToolsChanged)
public:
    explicit Linters(lsp::LanguageServers &servers, QObject *parent = nullptr);
    ~Linters() override;
    Q_DISABLE_COPY_MOVE(Linters)

    [[nodiscard]] QVariantList tools() const { return m_tools; }
    [[nodiscard]] QVariantList customLinters() const { return m_customLinters; }
    void setCustomLinters(const QVariantList &linters);
    [[nodiscard]] QVariantList custom() const { return m_customFound; }
    // The plugins' contributed linters (PluginHost pushes them as the manifests change).
    void setPluginLinters(const QVariantList &linters);
    [[nodiscard]] QVariantList pluginLinters() const { return m_pluginFound; }
    [[nodiscard]] QUrl folder() const { return onHost(m_root) ? QUrl{m_root} : QUrl::fromLocalFile(m_root); }
    [[nodiscard]] bool analyzing() const noexcept
    {
        return (m_flags & Listing) != 0U || !m_running.empty() || !m_queue.isEmpty() || m_parsing > 0;
    }
    [[nodiscard]] qint32 filesDone() const noexcept { return m_done; }
    [[nodiscard]] qint32 filesTotal() const noexcept { return m_total; }
    [[nodiscard]] QStringList notes() const { return m_notes; }
    [[nodiscard]] const QList<Finding> &findings() const noexcept { return m_findings; }
    [[nodiscard]] bool lintFiles() const noexcept { return (m_flags & LintFiles) != 0U; }
    void setLintFiles(bool lint);
    [[nodiscard]] QString hostToolsDestination() const { return m_hostToolsDestination; }
    [[nodiscard]] QVariantList hostTools() const { return m_hostTools; }
    // A file of a host's, named by its URL.
    [[nodiscard]] static bool onHost(const QString &file) { return file.startsWith(QLatin1StringView{"ssh://"}); }
    // How findings name `url`'s file: its path as the file system has it, a
    // host's by its URL (as Kode writes them); empty: neither.
    [[nodiscard]] static QString fileKey(const QUrl &url);

    // Lints `file` (a local path, or a host's file's URL) alone by its
    // project's linter, replacing its findings; nothing while `lintFiles` is off.
    void lintFile(const QString &file);
    // `file`'s findings as diagnostics in `text`: none when it has none, null
    // when they were found in another text of it (an edit since).
    [[nodiscard]] std::optional<QList<TextDocument::Diagnostic>>
    diagnosticsFor(const QString &file, const TextDocument &text) const;

    // Looks for the linters again (one installed since).
    Q_INVOKABLE void detect();
    // Puts the `index`th linter's install command on the clipboard.
    Q_INVOKABLE static void copyInstallCommand(qint32 index);
    // Lints every file of `folder` (here or on a host) by its language's
    // linter, replacing the folder's findings; false when nothing can.
    Q_INVOKABLE bool analyze(const QUrl &folder);
    Q_INVOKABLE void stop();
    // The analysis dropped (its findings, notes and what it read): memory back until the next one.
    Q_INVOKABLE void clear();
    // Looks for the linters on a host (Settings > Remote): hostTools.
    Q_INVOKABLE void detectOnHost(const QString &destination);
    Q_INVOKABLE void copyHostInstallCommand(qint32 index) const;
    // How an open document is found by its path (null: not open).
    void setDocumentFinder(std::function<Document *(const QString &)> finder) { m_finder = std::move(finder); }

    // A file to lint by plan `plan` (an analysis' linter).
    struct Job {
        QString file;
        // qmllint's: the import paths and resources its build lints it with.
        QStringList options;
        qsizetype plan{0};
    };

    // What apply() made.
    struct Applied {
        qsizetype made{0};
        // Fixes left: a file changed since the analysis, or not writable.
        qsizetype left{0};
    };
    // Makes the fixes of findings `indices` (no two overlapping), each file
    // once; the findings fixed leave, the rest in those files move with it.
    Applied apply(QList<qsizetype> indices);

signals:
    void toolsChanged();
    void customLintersChanged();
    void progressChanged();
    // The findings changed (more arrived, or fixed ones left).
    void findingsChanged();
    // Those of `files` changed (none: of every file).
    void filesLinted(const QStringList &files);
    void lintFilesChanged();
    void hostToolsChanged();
    // clang-tidy's fixes made in an open document, on these lines: unformatted, as it exports them.
    void fixedInDocument(kode::Document *document, const QList<kode::TextDocument::Lines> &lines);
    // The same, made in a file not open (written raw).
    void fixedOnDisk(const QString &file, const QList<kode::TextDocument::Lines> &lines);

private:
    static constexpr quint64 Listing{1U << 0U};
    static constexpr quint64 LintFiles{1U << 1U};

    // A linter as it runs: its program and arguments (placeholders left),
    // how its output is read, the files it lints.
    struct Plan {
        QString name;
        QString program;
        QStringList arguments;
        QStringList patterns;
        // Its row in the table; -1: the user's.
        qsizetype tool{-1};
    };
    // One file being linted, here (`process`) or on a host (`remote`, its
    // output gathered); `root`: its project's, linted alone (else the analysis').
    struct Run {
        Run();
        ~Run();
        Q_DISABLE_COPY_MOVE(Run)

        std::unique_ptr<QProcess> process;
        std::unique_ptr<remote::RemoteProcess> remote;
        std::unique_ptr<QTemporaryDir> temp;
        Job job;
        Plan plan;
        QString root;
        QString destination;
        // A host's clang-tidy writes its fixes there.
        QString remoteTemp;
        QByteArray output;
    };
    // A project as its files are linted alone: its folders and linters, then
    // (read on a worker) its compilation database's files and qmllint's options.
    struct Context {
        QList<Plan> plans;
        QmllintOptions qml;
        QSet<QString> database;
        // Not linted: the build folder, the git submodules.
        QStringList skipped;
        // Asked for before it was read.
        QStringList waiting;
        QString build;
        QString compileDatabase;
        // Its host's (empty: this Mac's).
        QString destination;
        // What its linters cannot do there.
        QStringList notes;
        quint64 flags{0U};
    };
    static constexpr quint64 ContextRead{1U << 0U};
    static constexpr quint64 ContextReading{1U << 1U};

    [[nodiscard]] QStringList folders() const;
    // A {syntax, command} entry with its program's `path` found (`searched`).
    [[nodiscard]] QVariantMap resolvedTool(const QVariant &item, const QStringList &searched) const;
    // The linters there are for (`destination`: a host's, as found there).
    [[nodiscard]] QList<Plan>
    plans(const QString &root, const QString &compileDatabase, QStringList &notes, const QString &destination = {})
        const;
    [[nodiscard]] std::unique_ptr<Run> launch(Job job, Plan plan, const QString &compileDatabase);
    void runFinished(Run *run);
    // Its output read into findings (on a worker), then `then` here.
    void readOutput(std::unique_ptr<Run> done, QStringList *notes, std::function<void(Parsed)> then);
    // Starts `run` (here or on its host); `done` when it ends.
    void start(Run &run, std::function<void()> done);

    // LintersHost.cpp: a host's projects.
    void detectHost(const QString &destination, std::function<void()> then);
    void readOsRelease(const QString &destination, const QJsonObject &found);
    void hostToolsFound(const QString &destination, const QJsonObject &found, QByteArrayView osRelease);
    [[nodiscard]] std::unique_ptr<Run>
    launchOnHost(Job job, Plan plan, const QString &compileDatabase, const QString &destination);
    // A project's findings dropped (a new analysis of it).
    void forget(const QString &root);
    void readHostOutput(std::unique_ptr<Run> done, const std::function<void(Parsed)> &then);
    bool analyzeOnHost(const QUrl &folder);
    void lintOnHost(const QUrl &file);
    // The context of a host's project at `root` read there, then `then`.
    void readHostContext(const QString &key, std::function<void()> then);
    void hostContextRead(const QString &key, const QList<remote::files::Entry> &found);
    void readHostDatabase(const QString &key);
    void findHostQml(const QString &key);
    void hostResponsesFound(const QString &key, quint64 generation, const QStringList &files);
    void hostProjectListed(const QString &key, quint64 generation, const QStringList &files);
    // A host's files under a folder (relative to it), as ⌘K lists them, to `found`.
    struct Search {
        QString key;
        void (Linters::*found)(const QString &, quint64, const QStringList &){nullptr};
        quint64 generation{0U};
        // ShowHidden: hidden files too (a build's .rcc).
        quint64 flags{0U};
    };
    static constexpr quint64 ShowHidden{1U << 0U};
    void searchOnHost(remote::Connection &connection, const QString &folder, const Search &search);
    [[nodiscard]] static bool uses(const QList<Plan> &plans, Output output);
    void readHostQml(const QString &key, QStringList responses, QmllintOptions qml);
    void hostContextDone(const QString &key);
    void listOnHost(quint64 generation, const QString &key);
    // A host's file the analysis read, fixed there unless it changed since.
    void applyOnHost(const QString &file, const QList<FileEdit> &edits);
    void contextRead(const QString &root, QmllintOptions qml, QSet<QString> database);
    void startFile(const QString &root, const QString &file);
    void fileParsed(const QString &file, Parsed parsed);
    void listed(quint64 generation, QList<Job> jobs);
    void startNext();
    void finished(Run *run, quint64 generation);
    void parsed(quint64 generation, Parsed parsed);
    void fileDone();
    [[nodiscard]] QStringList
    argumentsFor(const Plan &plan, const Job &job, const QString &compileDatabase, const QString &temp) const;
    // The rest of `file`'s findings (and fixes there) moved by `edits`, made.
    void moveFindings(const QString &file, const QList<FileEdit> &edits);
    // Applies one file's changes; false when it changed since its analysis.
    // The lines `made` (sorted, apart) cover in `text`, made.
    [[nodiscard]] static QList<TextDocument::Lines> linesIn(QStringView text, const QList<FileEdit> &made);
    // `raw`: clang-tidy's, the lines told (fixedInDocument()) when made in a document.
    bool applyToFile(const QString &file, QList<FileEdit> edits, bool raw);

    std::vector<std::unique_ptr<Run>> m_running;
    // Files linted alone.
    std::vector<std::unique_ptr<Run>> m_files;
    QHash<QString, Context> m_contexts;
    std::function<Document *(const QString &)> m_finder;
    QList<Plan> m_plans;
    QList<Job> m_queue;
    QList<Finding> m_findings;
    QSet<QString> m_seen;
    QHash<QString, size_t> m_hashes;
    QHash<QString, QString> m_found;
    QVariantList m_tools;
    QVariantList m_customLinters;
    QVariantList m_customFound;
    QVariantList m_pluginLinters;
    QVariantList m_pluginFound;
    QStringList m_notes;
    QString m_root;
    QString m_build;
    QString m_compileDatabase;
    QString m_sysroot;
    // Each host's linters found: name → path there.
    QHash<QString, QHash<QString, QString>> m_hostFound;
    QHash<QString, QList<std::function<void()>>> m_hostWaiting;
    // Each host project's (by its root's URL) waiting for its context.
    QHash<QString, QList<std::function<void()>>> m_contextWaiting;
    QVariantList m_hostTools;
    QString m_hostToolsDestination;
    // The analysis' host (empty: this Mac).
    QString m_destination;
    QTimer m_changed;
    lsp::LanguageServers *m_servers{nullptr};
    // Each analysis' number: a stopped one's results are dropped.
    quint64 m_generation{0U};
    quint64 m_flags{0U};
    // Outputs being read on workers.
    qint64 m_parsing{0};
    qint32 m_done{0};
    qint32 m_total{0};
};

} // namespace lint
} // namespace kode
