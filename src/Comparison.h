#pragma once

#include "TextDocument.h"

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

// Two texts of a file side by side (DiffView.qml; docs/GIT.md, "Diffs"),
// read-only: each side's text with blank lines where the other side has
// lines of its own, so a line faces the same line of the other side; each
// side numbered by its own lines, removed lines tinted on the left, added
// ones on the right. Or `unified`: one text, the removed lines before the
// added ones, numbered by the after side's lines. The diff is made on a
// worker (`ready` until then false); only the documents shown hold text.
class Comparison : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("A comparison is a document's.")
    Q_PROPERTY(kode::TextDocument *before READ before CONSTANT)
    Q_PROPERTY(kode::TextDocument *after READ after CONSTANT)
    Q_PROPERTY(kode::TextDocument *unifiedText READ unifiedText CONSTANT)
    Q_PROPERTY(bool unified READ unified WRITE setUnified NOTIFY changed)
    // Each side's title ("Index", "Working Tree").
    Q_PROPERTY(QStringList titles READ titles NOTIFY changed)
    Q_PROPERTY(qint32 changeCount READ changeCount NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
public:
    explicit Comparison(QObject *parent = nullptr);

    [[nodiscard]] TextDocument *before() noexcept { return &m_before; }
    [[nodiscard]] TextDocument *after() noexcept { return &m_after; }
    [[nodiscard]] TextDocument *unifiedText() noexcept { return &m_unified; }
    [[nodiscard]] bool unified() const noexcept { return m_unifiedShown != 0U; }
    void setUnified(bool unified);
    [[nodiscard]] QStringList titles() const { return m_titles; }
    [[nodiscard]] qint32 changeCount() const noexcept { return static_cast<qint32>(m_changes.size()); }
    [[nodiscard]] bool ready() const noexcept { return m_ready != 0U; }

    // `before` and `after` of the file named `fileName` (its syntax), compared anew.
    void setTexts(const QString &fileName, const QString &before, const QString &after, const QStringList &titles);
    // The first line of the change after (or before) `line`, round the end; -1: none.
    Q_INVOKABLE [[nodiscard]] qint32 changeFrom(qint32 line, bool forward) const;

    // Both sides as shown (any thread): the texts, their numbers and tints,
    // and where each change starts.
    struct Sides {
        QString before;
        QString after;
        QList<qint32> beforeNumbers;
        QList<qint32> afterNumbers;
        QList<Decorations::Band> beforeBands;
        QList<Decorations::Band> afterBands;
        // The changed words of the lines changed in pairs.
        QList<Decorations::Span> beforeSpans;
        QList<Decorations::Span> afterSpans;
        QList<qint32> changes;
    };
    // Unified: the one text in the `after` fields.
    [[nodiscard]] static Sides align(const QString &before, const QString &after, bool unified = false);

signals:
    void changed();

private:
    void compare();
    void show(Sides sides);

    TextDocument m_before;
    TextDocument m_after;
    TextDocument m_unified;
    QStringList m_titles;
    QString m_beforeText;
    QString m_afterText;
    QList<qint32> m_changes;
    // Answers to an older comparison are dropped.
    quint64 m_generation{0U};
    quint32 m_ready{0U};
    quint32 m_unifiedShown{0U};
};

} // namespace kode
