#pragma once

#include "Formatters.h"
#include "LanguageServers.h"
#include "Linters.h"
#include "TextDocument.h"

#include <QAbstractListModel>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

class Document;

namespace lsp
{

// Apply Fixes…: a document's problems that have a fix, grouped by check
// (clang-tidy's readability-…), each fix chosen or not; applied together in
// one undo step, a fix overlapping one already taken left for the next
// pass. clangd's fixes come with its diagnostics; other servers are asked
// for theirs (and their "fix all") over the whole document.
class Fixes : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(kode::Document *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(kode::lsp::LanguageServers *servers READ servers WRITE setServers NOTIFY serversChanged)
    // The project's analysis (Analyze Project), for the Project scope.
    Q_PROPERTY(kode::lint::Linters *linters READ linters WRITE setLinters NOTIFY lintersChanged)
    // Formats the lines clang-tidy's fixes change (they come unformatted).
    Q_PROPERTY(kode::format::Formatters *formatters READ formatters WRITE setFormatters NOTIFY formattersChanged)
    // The scope: the project's findings (else the document's problems).
    Q_PROPERTY(bool project READ project WRITE setProject NOTIFY projectChanged)
    // The project's folder: only the findings in its files are listed.
    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY folderChanged)
    // The last apply()'s fixes left: their file changed since the analysis.
    Q_PROPERTY(qint32 leftOut READ leftOut NOTIFY selectionChanged)
    // Followed while shown: read again as the problems change.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // Waiting for the server's fixes.
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(qint32 fixCount READ fixCount NOTIFY selectionChanged)
    Q_PROPERTY(qint32 selectedCount READ selectedCount NOTIFY selectionChanged)
    // Selected fixes that overlap one before them: left for the next pass.
    Q_PROPERTY(qint32 overlapping READ overlapping NOTIFY selectionChanged)
    // Every group collapsed (its fixes hidden).
    Q_PROPERTY(bool allCollapsed READ allCollapsed NOTIFY collapsedChanged)
    // Every fix chosen, some, or none (Qt::CheckState).
    Q_PROPERTY(qint32 allChecked READ allChecked NOTIFY selectionChanged)
public:
    enum Role : quint16 {
        IsGroupRole = Qt::UserRole + 1,
        TitleRole,
        SourceRole,
        CountRole,
        // Qt::CheckState: a group's partly when some of its fixes are.
        CheckedRole,
        LineRole,
        BeforeRole,
        AfterRole,
        PositionRole,
        ColumnRole,
        // Its file: relative to the project, and its URL.
        FileRole,
        FileUrlRole,
        // It has a fix (the project's findings are listed with or without).
        FixableRole,
        // A group's: its fixes hidden.
        CollapsedRole,
    };

    explicit Fixes(QObject *parent = nullptr);

    [[nodiscard]] qint32 rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, qint32 role) const override;
    [[nodiscard]] QHash<qint32, QByteArray> roleNames() const override;

    [[nodiscard]] Document *document() const { return m_document; }
    void setDocument(Document *document);
    [[nodiscard]] LanguageServers *servers() const { return m_servers; }
    void setServers(LanguageServers *servers);
    [[nodiscard]] bool active() const noexcept { return (m_flags & Active) != 0U; }
    void setActive(bool active);
    [[nodiscard]] bool loading() const noexcept { return (m_flags & Loading) != 0U; }
    [[nodiscard]] lint::Linters *linters() const { return m_linters; }
    void setLinters(lint::Linters *linters);
    [[nodiscard]] format::Formatters *formatters() const { return m_formatters; }
    void setFormatters(format::Formatters *formatters);
    [[nodiscard]] bool project() const noexcept { return (m_flags & Project) != 0U; }
    void setProject(bool project);
    [[nodiscard]] QUrl folder() const { return m_folder; }
    void setFolder(const QUrl &folder);
    [[nodiscard]] qint32 leftOut() const noexcept { return m_leftOut; }
    [[nodiscard]] qint32 fixCount() const;
    [[nodiscard]] qint32 selectedCount() const;
    [[nodiscard]] qint32 overlapping() const { return m_overlapping; }

    // A group's row: all its fixes on (or off when all are); a fix's: it.
    Q_INVOKABLE void toggle(qint32 row);
    // A group's row: its fixes hidden, or shown again.
    Q_INVOKABLE void toggleCollapsed(qint32 row);
    Q_INVOKABLE void setAllCollapsed(bool collapsed);
    // Chooses every fix, or none.
    Q_INVOKABLE void setAllChecked(bool checked);
    [[nodiscard]] qint32 allChecked() const;
    [[nodiscard]] bool allCollapsed() const;
    // Makes the selected fixes, one undo step; those overlapping wait.
    Q_INVOKABLE void apply();
    // Reads the problems again (and asks the server where it must).
    Q_INVOKABLE void reload();

signals:
    void documentChanged();
    void serversChanged();
    void lintersChanged();
    void formattersChanged();
    void projectChanged();
    void folderChanged();
    void activeChanged();
    void loadingChanged();
    void selectionChanged();
    void collapsedChanged();

private:
    static constexpr quint64 Active{1U << 0U};
    static constexpr quint64 Loading{1U << 1U};
    static constexpr quint64 Project{1U << 2U};
    // The project's list no longer matches the analysis (read again once shown).
    static constexpr quint64 ProjectStale{1U << 3U};

    // One fix: its changes to the document, and to other files (a
    // WorkspaceEdit's `changes` without the document's).
    struct Item {
        QString code;
        QString source;
        QString title;
        QString before;
        QString after;
        // A project finding's file (empty: the document) and its fix's edits.
        QString file;
        QList<TextDocument::Change> changes;
        QList<lint::FileEdit> edits;
        QJsonObject elsewhere;
        // The server's command, run after its edit: alone, its arguments meant for the text as it is.
        QJsonObject command;
        qsizetype position{0};
        qsizetype line{0};
        qsizetype column{0};
        // Its index in the analysis' findings (-1: a document's).
        qsizetype finding{-1};

        [[nodiscard]] bool fixable() const
        {
            return !changes.isEmpty() || !edits.isEmpty() || !elsewhere.isEmpty() || !command.isEmpty();
        }
    };
    // A row: a group's header (`item` -1) or one of its fixes.
    struct Row {
        qint32 group{0};
        qint32 item{-1};
    };
    struct Group {
        QString code;
        QString source;
        QList<qint32> items;
    };

    // The fixes that came with the diagnostics (clangd's, the linter's).
    [[nodiscard]] QList<Item> inlineItems() const;
    void readProject();
    void serverFixes(const QUrl &uri, const QJsonArray &actions);
    // Items in by group, the rows built from them.
    void setItems(QList<Item> items);
    // The rows of the groups and of the fixes of those not collapsed.
    void layOutRows();
    void describe(Item &item) const;
    // The selected items that fit (no overlap), in order, and how many do not.
    struct Taken {
        QList<qint32> items;
        qsizetype left{0};
    };
    [[nodiscard]] Taken taken() const;
    // Where a fix changes text: a file ("": the document) and characters [start, end].
    struct Span {
        QString file;
        qsizetype start{0};
        qsizetype end{0};
    };
    [[nodiscard]] static QList<Span> spansOf(const Item &item);
    void applyProject();
    void selectionMade();
    void setLoading(bool loading);

    QList<Item> m_items;
    QList<bool> m_checked;
    QList<Group> m_groups;
    QList<Row> m_rows;
    // Checks turned off, kept across reloads.
    QSet<QString> m_off;
    // The checks expanded (the rest collapsed: a group opened when wanted), kept as the list is read again.
    QSet<QString> m_expanded;
    QPointer<Document> m_document;
    QPointer<LanguageServers> m_servers;
    QPointer<lint::Linters> m_linters;
    QPointer<format::Formatters> m_formatters;
    // The folder's path as the file system has it, with a trailing '/'.
    QString m_folderPath;
    QUrl m_folder;
    quint64 m_flags{ProjectStale};
    // Each request's number: only the last one's answer counts.
    qint64 m_request{0};
    qint32 m_overlapping{0};
    qint32 m_leftOut{0};
};

} // namespace lsp
} // namespace kode
