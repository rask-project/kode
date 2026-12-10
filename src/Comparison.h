#pragma once

#include "TextDocument.h"
#include "format/TextDiff.h"

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <algorithm>

namespace kode
{

// Two texts of a file side by side (DiffView.qml; docs/GIT.md, "Diffs"),
// read-only: each side's text with blank lines where the other side has
// lines of its own, so a line faces the same line of the other side; each
// side numbered by its own lines, removed lines tinted on the left, added
// ones on the right. Or `unified`: one text, the removed lines before the
// added ones, numbered by the after side's lines. The diff is made on a
// worker (`ready` until then false); only the documents shown hold text.
// A review (`reviewing`, a plugin's Workspace.review()): each change accepted
// or rejected by the actions above it, the text with the accepted ones given
// back by complete().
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
    Q_PROPERTY(bool reviewing READ reviewing NOTIFY changed)
    // A review's changes neither accepted nor rejected yet.
    Q_PROPERTY(qint32 undecided READ undecided NOTIFY decisionsChanged)
public:
    enum Decision : quint8 {
        Undecided,
        Accepted,
        Rejected,
    };
    Q_ENUM(Decision)

    explicit Comparison(QObject *parent = nullptr);

    [[nodiscard]] TextDocument *before() noexcept { return &m_before; }
    [[nodiscard]] TextDocument *after() noexcept { return &m_after; }
    [[nodiscard]] TextDocument *unifiedText() noexcept { return &m_unified; }
    [[nodiscard]] bool unified() const noexcept { return m_unifiedShown != 0U; }
    void setUnified(bool unified);
    [[nodiscard]] QStringList titles() const { return m_titles; }
    [[nodiscard]] qint32 changeCount() const noexcept { return static_cast<qint32>(m_changes.size()); }
    [[nodiscard]] bool ready() const noexcept { return m_ready != 0U; }
    [[nodiscard]] bool reviewing() const noexcept { return m_reviewing != 0U; }
    [[nodiscard]] qint32 undecided() const { return static_cast<qint32>(std::ranges::count(m_decisions, Undecided)); }

    // `before` and `after` of the file named `fileName` (its syntax), compared anew.
    void setTexts(const QString &fileName, const QString &before, const QString &after, const QStringList &titles);
    // `before` and `after` of `file` to review, change by change.
    void review(const QUrl &file, const QString &before, const QString &after, const QStringList &titles);
    // A review's change `change` (in order) accepted, rejected or undecided again.
    Q_INVOKABLE void decide(qint32 change, kode::Comparison::Decision decision);
    // Every change so.
    Q_INVOKABLE void decideAll(kode::Comparison::Decision decision);
    // The review's end: the text with the changes accepted (undecided ones too) given back.
    Q_INVOKABLE void complete();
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
        // Where each change ends (past its last line) as shown.
        QList<qint32> changeEnds;
        // Every change of the texts (those of a final '\n' alone are not shown) and, for each
        // one shown, its index there.
        QList<format::LineChange> lineChanges;
        QList<qint32> shownChanges;
    };
    // Unified: the one text in the `after` fields.
    [[nodiscard]] static Sides align(const QString &before, const QString &after, bool unified = false);
    // `before` with each change of `changes` it `takes` made: `after`'s lines for theirs.
    [[nodiscard]] static QString reviewed(
        const QString &before,
        const QString &after,
        const QList<format::LineChange> &changes,
        const QList<bool> &takes
    );

signals:
    void changed();
    // New texts shown for the first time (not again for Inline): a view goes to the first change.
    void textsShown();
    void decisionsChanged();
    // complete(): `text`, `file`'s with the changes accepted; the rejected ones, by line.
    void reviewCompleted(const QUrl &file, const QString &text, const QList<kode::format::LineChange> &rejected);

private:
    void compare();
    void show(Sides sides);
    // The review's actions and the rejected changes' tints, over the bands shown.
    void decorate();
    void actionActivated(const QString &key);

    TextDocument m_before;
    TextDocument m_after;
    TextDocument m_unified;
    QStringList m_titles;
    QString m_beforeText;
    QString m_afterText;
    QList<qint32> m_changes;
    QList<qint32> m_changeEnds;
    QList<format::LineChange> m_lineChanges;
    QList<qint32> m_shownChanges;
    // The bands as aligned, before a review's decisions tint them.
    QList<Decorations::Band> m_beforeBands;
    QList<Decorations::Band> m_afterBands;
    QList<Decision> m_decisions;
    QUrl m_file;
    // Answers to an older comparison are dropped.
    quint64 m_generation{0U};
    quint32 m_ready{0U};
    quint32 m_unifiedShown{0U};
    quint32 m_reviewing{0U};
    // setTexts() since the last show().
    quint32 m_fresh{0U};
};

} // namespace kode
