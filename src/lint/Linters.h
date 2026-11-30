#pragma once

#include "LintOutput.h"
#include "TextDocument.h"

#include <QFuture>
#include <QHash>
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

namespace lsp
{
class LanguageServers;
} // namespace lsp

namespace lint
{

// How a linter's output is read.
enum class Output : quint8 {
    ClangTidy,
    Qmllint,
    Ruff,
    Shellcheck,
    // Lines as compilers write them (a custom linter's).
    Compiler,
};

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
// fixes in open documents (one undo step each) and in files on disk.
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
    // The analysis: its folder, whether it runs, files done of all.
    Q_PROPERTY(QUrl folder READ folder NOTIFY progressChanged)
    Q_PROPERTY(bool analyzing READ analyzing NOTIFY progressChanged)
    Q_PROPERTY(qint32 filesDone READ filesDone NOTIFY progressChanged)
    Q_PROPERTY(qint32 filesTotal READ filesTotal NOTIFY progressChanged)
    // What it could not do (a linter without a build folder, one that failed).
    Q_PROPERTY(QStringList notes READ notes NOTIFY progressChanged)
    // Each file linted alone as it opens and as it is saved.
    Q_PROPERTY(bool lintFiles READ lintFiles WRITE setLintFiles NOTIFY lintFilesChanged)
public:
    explicit Linters(lsp::LanguageServers &servers, QObject *parent = nullptr);
    ~Linters() override;
    Q_DISABLE_COPY_MOVE(Linters)

    [[nodiscard]] QVariantList tools() const { return m_tools; }
    [[nodiscard]] QVariantList customLinters() const { return m_customLinters; }
    void setCustomLinters(const QVariantList &linters);
    [[nodiscard]] QVariantList custom() const { return m_customFound; }
    [[nodiscard]] QUrl folder() const { return QUrl::fromLocalFile(m_root); }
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

    // Lints `file` (a local one) alone by its project's linter, replacing its
    // findings; nothing while `lintFiles` is off.
    void lintFile(const QString &file);
    // `file`'s findings as diagnostics in `text`: none when it has none, null
    // when they were found in another text of it (an edit since).
    [[nodiscard]] std::optional<QList<TextDocument::Diagnostic>>
    diagnosticsFor(const QString &file, const TextDocument &text) const;

    // Looks for the linters again (one installed since).
    Q_INVOKABLE void detect();
    // Puts the `index`th linter's install command on the clipboard.
    Q_INVOKABLE static void copyInstallCommand(qint32 index);
    // Lints every file of `folder` (a local one) by its language's linter,
    // replacing the findings; false when nothing can.
    Q_INVOKABLE bool analyze(const QUrl &folder);
    Q_INVOKABLE void stop();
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
    // One file being linted; `root`: its project's, linted alone (else the analysis').
    struct Run {
        std::unique_ptr<QProcess> process;
        std::unique_ptr<QTemporaryDir> temp;
        Job job;
        Plan plan;
        QString root;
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
        quint64 flags{0U};
    };
    static constexpr quint64 ContextRead{1U << 0U};
    static constexpr quint64 ContextReading{1U << 1U};

    [[nodiscard]] QStringList folders() const;
    [[nodiscard]] QList<Plan> plans(const QString &compileDatabase, QStringList &notes) const;
    [[nodiscard]] std::unique_ptr<Run> launch(Job job, Plan plan, const QString &compileDatabase);
    void runFinished(Run *run);
    [[nodiscard]] QFuture<Parsed> parseOutput(std::unique_ptr<Run> done, QStringList *notes);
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
    bool applyToFile(const QString &file, QList<FileEdit> edits);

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
    QStringList m_notes;
    QString m_root;
    QString m_build;
    QString m_compileDatabase;
    QString m_sysroot;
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
