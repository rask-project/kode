#include "Decorations.h"

#include <algorithm>

namespace kode
{

namespace
{

// Lines line..line + removed of `list` became line..line + inserted, those inserted `value`.
template <typename T> void replaceLines(QList<T> &list, qsizetype line, qsizetype removed, qsizetype inserted, T value)
{
    if (line + 1 > list.size()) {
        return;
    }
    list.remove(line + 1, std::min(removed, list.size() - line - 1));
    list.insert(line + 1, inserted, value);
}

} // namespace

void Decorations::setMarks(QList<quint8> marks, QObject *tip)
{
    m_marks = std::move(marks);
    m_markTip = tip;
}

void Decorations::setLabels(QList<Label> labels, QList<qint32> lineLabels, qint32 editedLabel, QObject *tip)
{
    const auto longest{std::ranges::max_element(labels, {}, [](const Label &label) { return label.column.size(); })};
    m_columnLength = longest == labels.end() ? 0 : longest->column.size();
    m_labels = std::move(labels);
    m_lineLabels = std::move(lineLabels);
    m_editedLabel = editedLabel;
    m_tip = tip;
}

void Decorations::setBands(QList<Band> bands)
{
    m_bands = std::move(bands);
}

void Decorations::setSpans(QList<Span> spans)
{
    m_spans = std::move(spans);
}

QSpan<const Decorations::Span> Decorations::spansOn(qsizetype line) const noexcept
{
    const auto [first, last]{std::ranges::equal_range(m_spans, line, {}, &Span::line)};
    return {first, last};
}

void Decorations::setActions(QList<Action> actions)
{
    std::ranges::stable_sort(actions, {}, &Action::line);
    m_actions = std::move(actions);
}

QSpan<const Decorations::Action> Decorations::actionsOn(qsizetype line) const noexcept
{
    const auto [first, last]{std::ranges::equal_range(m_actions, line, {}, &Action::line)};
    return {first, last};
}

QList<qsizetype> Decorations::actionLines() const
{
    QList<qsizetype> lines;
    for (const Action &action : m_actions) {
        if (lines.isEmpty() || lines.back() != action.line) {
            lines.append(action.line);
        }
    }
    return lines;
}

void Decorations::clear()
{
    m_actions.clear();
    m_labels.clear();
    m_lineLabels.clear();
    m_bands.clear();
    m_spans.clear();
    m_marks.clear();
    m_columnLength = 0;
}

void Decorations::linesReplaced(qsizetype line, qsizetype removedLines, qsizetype insertedLines)
{
    replaceLines<quint8>(m_marks, line, removedLines, insertedLines, 0U);
    if (line < m_lineLabels.size()) {
        m_lineLabels[line] = m_editedLabel;
        replaceLines<qint32>(m_lineLabels, line, removedLines, insertedLines, m_editedLabel);
    }
    const qsizetype delta{insertedLines - removedLines};
    const auto moved{[line, removedLines, insertedLines, delta](qsizetype at) {
        if (at <= line) {
            return at;
        }
        return at > line + removedLines ? at + delta : line + insertedLines;
    }};
    for (Band &band : m_bands) {
        const qsizetype first{moved(band.first)};
        band.count = std::max<qsizetype>(0, moved(band.first + band.count - 1) - first + 1);
        band.first = first;
    }
    m_bands.removeIf([](const Band &band) { return band.count == 0; });
    // Those on the lines edited go; the rest move with their lines.
    m_spans.removeIf([line, removedLines](const Span &span) {
        return span.line >= line && span.line <= line + removedLines;
    });
    for (Span &span : m_spans) {
        span.line = moved(span.line);
    }
    m_actions.removeIf([line, removedLines](const Action &action) {
        return action.line >= line && action.line <= line + removedLines;
    });
    for (Action &action : m_actions) {
        action.line = moved(action.line);
    }
}

quint32 Decorations::mark(qsizetype line) const noexcept
{
    return line >= 0 && line < m_marks.size() ? m_marks.at(line) : 0U;
}

const Decorations::Label *Decorations::label(qsizetype line) const noexcept
{
    if (line < 0 || line >= m_lineLabels.size()) {
        return nullptr;
    }
    const qint32 index{m_lineLabels.at(line)};
    return index >= 0 && index < m_labels.size() ? &m_labels.at(index) : nullptr;
}

} // namespace kode
