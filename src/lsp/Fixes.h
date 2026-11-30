#pragma once

#include "LanguageServers.h"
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
    // Followed while shown: read again as the problems change.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // Waiting for the server's fixes.
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(qint32 fixCount READ fixCount NOTIFY selectionChanged)
    Q_PROPERTY(qint32 selectedCount READ selectedCount NOTIFY selectionChanged)
    // Selected fixes that overlap one before them: left for the next pass.
    Q_PROPERTY(qint32 overlapping READ overlapping NOTIFY selectionChanged)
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
    [[nodiscard]] qint32 fixCount() const { return static_cast<qint32>(m_items.size()); }
    [[nodiscard]] qint32 selectedCount() const;
    [[nodiscard]] qint32 overlapping() const { return m_overlapping; }

    // A group's row: all its fixes on (or off when all are); a fix's: it.
    Q_INVOKABLE void toggle(qint32 row);
    // Makes the selected fixes, one undo step; those overlapping wait.
    Q_INVOKABLE void apply();
    // Reads the problems again (and asks the server where it must).
    Q_INVOKABLE void reload();

signals:
    void documentChanged();
    void serversChanged();
    void activeChanged();
    void loadingChanged();
    void selectionChanged();

private:
    static constexpr quint64 Active{1U << 0U};
    static constexpr quint64 Loading{1U << 1U};

    // One fix: its changes to the document, and to other files (a
    // WorkspaceEdit's `changes` without the document's).
    struct Item {
        QString code;
        QString source;
        QString title;
        QString before;
        QString after;
        QList<TextDocument::Change> changes;
        QJsonObject elsewhere;
        qsizetype position{0};
        qsizetype line{0};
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

    void readInline();
    void serverFixes(const QUrl &uri, const QJsonArray &actions);
    // Items in by group, the rows built from them.
    void setItems(QList<Item> items);
    void describe(Item &item) const;
    // The selected items that fit (no overlap), in order, and how many do not.
    struct Taken {
        QList<qint32> items;
        qsizetype left{0};
    };
    [[nodiscard]] Taken taken() const;
    void selectionMade();
    void setLoading(bool loading);

    QList<Item> m_items;
    QList<bool> m_checked;
    QList<Group> m_groups;
    QList<Row> m_rows;
    // Checks turned off, kept across reloads.
    QSet<QString> m_off;
    QPointer<Document> m_document;
    QPointer<LanguageServers> m_servers;
    quint64 m_flags{0U};
    qint32 m_overlapping{0};
    // Each request's number: only the last one's answer counts.
    qint32 m_request{0};
};

} // namespace lsp
} // namespace kode
