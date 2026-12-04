#pragma once

#include <QColor>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSpan>
#include <QString>

namespace kode
{

// What a plugin shows on a document's lines beside its text (git's changed
// lines and blame), each kind set as a whole and moved by edits until set
// again: a mark per line in the gutter, labels (a run of lines sharing one:
// a commit) shown after the caret's line and in a gutter column, and bands
// of lines tinted.
class Decorations
{
public:
    // A line's change against a base (git's index).
    static constexpr quint32 Added{1U};
    static constexpr quint32 Changed{2U};
    // Lines were removed just above it.
    static constexpr quint32 RemovedAbove{4U};
    // Lines were removed just below it (the last).
    static constexpr quint32 RemovedBelow{8U};
    // In conflict (git's markers).
    static constexpr quint32 Conflict{16U};

    // What lines share: the text after the caret's line, the gutter
    // column's, the column's color bar, and the plugin's key (a commit).
    struct Label {
        QString key;
        QString annotation;
        QString column;
        QColor color;
    };
    // Lines first..first + count - 1 tinted.
    struct Band {
        qsizetype first{0};
        qsizetype count{0};
        QColor color;
    };

    // A link after a line's text; a click tells its plugin `key`.
    struct Action {
        QString key;
        QString text;
        // Invalid: the text's.
        QColor color;
        qsizetype line{0};
    };

    // Characters start..start + length - 1 of a line tinted (a comparison's changed words).
    struct Span {
        qsizetype line{0};
        qsizetype start{0};
        qsizetype length{0};
        QColor color;
    };

    // Each line's marks from the first; lines past them have none; `tip`
    // the plugin's component shown for a clicked mark.
    void setMarks(QList<quint8> marks, QObject *tip);
    // `lineLabels`: each line's label (an index in `labels`, -1: none) from
    // the first; `editedLabel` the one an edited line gets (-1: none);
    // `tip` the plugin's component shown over a label.
    void setLabels(QList<Label> labels, QList<qint32> lineLabels, qint32 editedLabel, QObject *tip);
    void setBands(QList<Band> bands);
    // Sorted by line.
    void setSpans(QList<Span> spans);
    void setActions(QList<Action> actions);
    void setColumnShown(bool shown) noexcept { m_columnShown = shown ? 1U : 0U; }
    // New text: nothing applies to it.
    void clear();
    // Lines line..line + removedLines became line..line + insertedLines.
    void linesReplaced(qsizetype line, qsizetype removedLines, qsizetype insertedLines);

    [[nodiscard]] bool hasMarks() const noexcept { return !m_marks.isEmpty(); }
    [[nodiscard]] bool hasLabels() const noexcept { return !m_lineLabels.isEmpty(); }
    [[nodiscard]] bool hasBands() const noexcept { return !m_bands.isEmpty(); }
    [[nodiscard]] quint32 mark(qsizetype line) const noexcept;
    // Null: none.
    [[nodiscard]] const Label *label(qsizetype line) const noexcept;
    [[nodiscard]] const QList<Band> &bands() const noexcept { return m_bands; }
    [[nodiscard]] bool hasSpans() const noexcept { return !m_spans.isEmpty(); }
    [[nodiscard]] bool hasActions() const noexcept { return !m_actions.isEmpty(); }
    // The lines with actions, each once, in order.
    [[nodiscard]] QList<qsizetype> actionLines() const;
    // `line`'s actions, in order.
    [[nodiscard]] QSpan<const Action> actionsOn(qsizetype line) const noexcept;
    // `line`'s spans.
    [[nodiscard]] QSpan<const Span> spansOn(qsizetype line) const noexcept;
    [[nodiscard]] QObject *tip() const noexcept { return m_tip; }
    [[nodiscard]] QObject *markTip() const noexcept { return m_markTip; }
    // The gutter column shows (with labels to show).
    [[nodiscard]] bool columnShown() const noexcept { return columnWanted() && hasLabels(); }
    [[nodiscard]] bool columnWanted() const noexcept { return m_columnShown != 0U; }
    // Its labels' longest column text, in characters.
    [[nodiscard]] qsizetype columnLength() const noexcept { return m_columnLength; }

private:
    QList<Label> m_labels;
    QList<qint32> m_lineLabels;
    QList<Band> m_bands;
    QList<Span> m_spans;
    QList<Action> m_actions;
    QList<quint8> m_marks;
    QPointer<QObject> m_tip;
    QPointer<QObject> m_markTip;
    qsizetype m_columnLength{0};
    qint32 m_editedLabel{-1};
    quint32 m_columnShown{0U};
};

} // namespace kode
