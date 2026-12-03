#include "Merge.h"

#include <QColor>

#include <algorithm>
#include <ranges>
#include <utility>

namespace kode
{

namespace
{

const QColor currentTint{0x3f, 0xb9, 0x50, 0x30};
const QColor incomingTint{0x38, 0x8b, 0xfd, 0x30};
const QColor baseTint{0x80, 0x80, 0x80, 0x24};
const QColor unresolvedTint{0xf8, 0x51, 0x49, 0x30};
const QColor bothTint{0xa3, 0x71, 0xf7, 0x30};
const QColor editedTint{0xd2, 0x99, 0x22, 0x30};
const QColor currentColor{0x3f, 0xb9, 0x50};
const QColor incomingColor{0x38, 0x8b, 0xfd};

// A marker line: `marker` (7 characters) alone or followed by a space and a name.
bool isMarker(const QString &line, QLatin1StringView marker)
{
    return line.startsWith(marker) && (line.size() == marker.size() || line.at(marker.size()) == u' ');
}

QString nameOf(const QString &line)
{
    return line.sliced(std::min<qsizetype>(line.size(), 8)).trimmed();
}

// `lines` as a result's text: each line ended.
QString joined(const QStringList &lines)
{
    QString text;
    for (const QString &line : lines) {
        text += line;
        text += u'\n';
    }
    return text;
}

// One pane: its lines and each one's number (0: a line added to face the other side's).
struct Pane {
    QStringList lines;
    QList<qint32> numbers;
    qsizetype next{1};

    void add(const QString &line)
    {
        lines.append(line);
        numbers.append(static_cast<qint32>(next++));
    }
    // `side`'s lines, then blank ones up to `count`.
    void addPadded(const QStringList &side, qsizetype count)
    {
        for (const QString &line : side) {
            add(line);
        }
        for (qsizetype at{side.size()}; at < count; ++at) {
            lines.append(QString{});
            numbers.append(0);
        }
    }
};

} // namespace

Merge::Merge(QObject *parent) : QObject{parent}
{
    m_incoming.setReadOnly(true);
    m_current.setReadOnly(true);
    m_base.setReadOnly(true);
    connect(&m_result, &TextDocument::replaced, this, &Merge::resultReplaced);
    connect(&m_current, &TextDocument::actionActivated, this, [this](qsizetype line, const QString &key) {
        actionActivated(Current, line, key);
    });
    connect(&m_incoming, &TextDocument::actionActivated, this, [this](qsizetype line, const QString &key) {
        actionActivated(Incoming, line, key);
    });
    connect(&m_result, &TextDocument::actionActivated, this, [this](qsizetype line, const QString &key) {
        actionActivated(0U, line, key);
    });
}

void Merge::setText(const QUrl &file, const QString &text)
{
    m_file = file;
    m_conflicts.clear();
    m_hasBase = 0U;
    Pane current;
    Pane incoming;
    Pane base;
    QStringList result;
    qsizetype resultLength{0};
    // The part of a conflict being read: none (common lines), current, base, incoming.
    enum class Part : quint8 {
        None,
        Current,
        Base,
        Incoming
    };
    Part part{Part::None};
    Conflict reading;
    const QStringList lines{text.split(u'\n')};
    const auto addCommon{[&](const QString &line) {
        current.add(line);
        incoming.add(line);
        base.add(line);
        result.append(line);
        resultLength += line.size() + 1;
    }};
    for (const QString &line : lines) {
        if (part == Part::None) {
            if (isMarker(line, QLatin1StringView{"<<<<<<<"})) {
                reading = Conflict{};
                reading.markers.append(line);
                m_currentName = nameOf(line);
                part = Part::Current;
            } else {
                addCommon(line);
            }
            continue;
        }
        reading.markers.append(line);
        if (isMarker(line, QLatin1StringView{"|||||||"}) && part == Part::Current) {
            part = Part::Base;
            m_hasBase = 1U;
        } else if (isMarker(line, QLatin1StringView{"======="}) && part != Part::Incoming) {
            part = Part::Incoming;
        } else if (isMarker(line, QLatin1StringView{">>>>>>>"}) && part == Part::Incoming) {
            m_incomingName = nameOf(line);
            const qsizetype count{
                std::max({reading.current.size(), reading.incoming.size(), reading.base.size(), qsizetype{1}})
            };
            reading.paneLine = current.lines.size();
            reading.paneLines = count;
            current.addPadded(reading.current, count);
            incoming.addPadded(reading.incoming, count);
            base.addPadded(reading.base, count);
            reading.start = resultLength;
            for (const QString &each : std::as_const(reading.markers)) {
                result.append(each);
                resultLength += each.size() + 1;
            }
            reading.end = resultLength;
            m_conflicts.append(std::exchange(reading, Conflict{}));
            part = Part::None;
        } else if (part == Part::Current) {
            reading.current.append(line);
        } else if (part == Part::Base) {
            reading.base.append(line);
        } else {
            reading.incoming.append(line);
        }
    }
    // Markers left open: plain lines.
    if (part != Part::None) {
        for (const QString &line : std::as_const(reading.markers)) {
            addCommon(line);
        }
    }
    const QString fileName{file.fileName()};
    for (const auto &[document, pane] :
         {std::pair{&m_current, &current}, std::pair{&m_incoming, &incoming}, std::pair{&m_base, &base}}) {
        document->setLineNumbers(pane->numbers);
        document->setText(pane->lines.join(u'\n'));
        document->detectSyntax(fileName);
    }
    m_result.setText(result.join(u'\n'));
    m_result.detectSyntax(fileName);
    m_states.clear();
    decorate();
    emit changed();
}

QStringList Merge::resultLines(const Conflict &conflict) const
{
    QString text{m_result.buffer().text(conflict.start, conflict.end - conflict.start)};
    if (text.isEmpty()) {
        return {};
    }
    if (text.endsWith(u'\n')) {
        text.chop(1);
    }
    return text.split(u'\n');
}

Merge::State Merge::state(qint32 conflict) const
{
    if (conflict < 0 || conflict >= m_conflicts.size()) {
        return Unresolved;
    }
    const Conflict &found{m_conflicts.at(conflict)};
    const QStringList lines{resultLines(found)};
    if (lines == found.markers) {
        return Unresolved;
    }
    if (lines == found.current) {
        return CurrentTaken;
    }
    if (lines == found.incoming) {
        return IncomingTaken;
    }
    if (lines == found.current + found.incoming) {
        return BothTaken;
    }
    if (lines == found.incoming + found.current) {
        return BothSwapped;
    }
    return Edited;
}

void Merge::setResultText(qint32 conflict, const QStringList &lines)
{
    const Conflict &found{m_conflicts.at(conflict)};
    const qsizetype start{found.start};
    m_result.replace(start, found.end - found.start, joined(lines), false, {.cursor = start, .anchor = start});
}

void Merge::toggle(qint32 conflict, quint32 side)
{
    if (conflict < 0 || conflict >= m_conflicts.size()) {
        return;
    }
    const State was{state(conflict)};
    const quint32 taken{
        was == CurrentTaken                      ? Current
        : was == IncomingTaken                   ? Incoming
        : was == BothTaken || was == BothSwapped ? Current | Incoming
                                                 : 0U
    };
    const quint32 now{taken ^ side};
    const Conflict &found{m_conflicts.at(conflict)};
    // Both: in the order they were, current first when one is added.
    const QStringList both{
        was == BothSwapped && now == (Current | Incoming) ? found.incoming + found.current
                                                          : found.current + found.incoming
    };
    setResultText(
        conflict,
        now == 0U         ? found.markers
        : now == Current  ? found.current
        : now == Incoming ? found.incoming
                          : both
    );
}

void Merge::acceptAll(quint32 sides)
{
    // From the last: an edit moves only what follows it.
    for (qint32 conflict{count() - 1}; conflict >= 0; --conflict) {
        const Conflict &found{m_conflicts.at(conflict)};
        setResultText(
            conflict,
            sides == 0U         ? found.markers
            : sides == Current  ? found.current
            : sides == Incoming ? found.incoming
                                : found.current + found.incoming
        );
    }
}

qint32 Merge::conflictFrom(qint32 line, bool forward) const
{
    if (m_conflicts.isEmpty()) {
        return -1;
    }
    const TextBuffer &buffer{m_result.buffer()};
    const auto lineOf{[&buffer](const Conflict &conflict) { return buffer.lineAt(conflict.start); }};
    if (forward) {
        const auto next{std::ranges::find_if(m_conflicts, [&](const Conflict &each) { return lineOf(each) > line; })};
        return next != m_conflicts.end() ? static_cast<qint32>(next - m_conflicts.begin()) : 0;
    }
    const auto previous{std::ranges::find_if(m_conflicts | std::views::reverse, [&](const Conflict &each) {
        return lineOf(each) < line;
    })};
    return previous != std::ranges::rend(m_conflicts)
               ? static_cast<qint32>(std::ranges::rend(m_conflicts) - previous - 1)
               : count() - 1;
}

qint32 Merge::resultLine(qint32 conflict) const
{
    return conflict < 0 || conflict >= m_conflicts.size()
               ? -1
               : static_cast<qint32>(m_result.buffer().lineAt(m_conflicts.at(conflict).start));
}

qint32 Merge::paneLine(qint32 conflict) const
{
    return conflict < 0 || conflict >= m_conflicts.size() ? -1 : static_cast<qint32>(m_conflicts.at(conflict).paneLine);
}

void Merge::complete()
{
    emit completed(m_file, m_result.text());
}

void Merge::resultReplaced(qsizetype position, const QString &removed, const QString &inserted)
{
    const qsizetype removedEnd{position + removed.size()};
    const qsizetype delta{inserted.size() - removed.size()};
    for (Conflict &conflict : m_conflicts) {
        const bool empty{conflict.start == conflict.end};
        // Wholly before it (an insertion at its start too, unless it is empty).
        if (removedEnd < conflict.start || (removedEnd == conflict.start && (!removed.isEmpty() || !empty))) {
            conflict.start += delta;
            conflict.end += delta;
            continue;
        }
        if (position > conflict.end || (position == conflict.end && !empty)) {
            continue;
        }
        // Touching it: it takes the edit in.
        conflict.start = std::min(conflict.start, position);
        conflict.end = std::max(conflict.end, removedEnd) + delta;
    }
    decorate();
}

qint32 Merge::conflictWithPaneLine(qsizetype line) const
{
    const auto found{std::ranges::find_if(m_conflicts, [line](const Conflict &conflict) {
        return line >= conflict.paneLine && line < conflict.paneLine + conflict.paneLines;
    })};
    return found != m_conflicts.end() ? static_cast<qint32>(found - m_conflicts.begin()) : -1;
}

void Merge::actionActivated(quint32 side, qsizetype line, const QString &key)
{
    if (side != 0U) {
        toggle(conflictWithPaneLine(line), side);
        return;
    }
    // The result's: "<action>:<conflict>".
    const qint32 conflict{key.section(u':', 1).toInt()};
    if (key.startsWith(u"swap:")) {
        const Conflict &found{m_conflicts.at(conflict)};
        setResultText(
            conflict,
            state(conflict) == BothSwapped ? found.current + found.incoming : found.incoming + found.current
        );
    } else if (key.startsWith(u"reset:")) {
        setResultText(conflict, m_conflicts.at(conflict).markers);
    }
}

struct Merge::Looks {
    QList<Decorations::Band> currentBands;
    QList<Decorations::Band> incomingBands;
    QList<Decorations::Band> baseBands;
    QList<Decorations::Band> resultBands;
    QList<Decorations::Action> currentActions;
    QList<Decorations::Action> incomingActions;
    QList<Decorations::Action> resultActions;
};

namespace
{

QColor tintOf(Merge::State state)
{
    switch (state) {
    case Merge::Unresolved:
        return unresolvedTint;
    case Merge::CurrentTaken:
        return currentTint;
    case Merge::IncomingTaken:
        return incomingTint;
    case Merge::Edited:
        return editedTint;
    case Merge::BothTaken:
    case Merge::BothSwapped:
        break;
    }
    return bothTint;
}

} // namespace

void Merge::addLooks(Looks &looks, qint32 at, State state) const
{
    const Conflict &conflict{m_conflicts.at(at)};
    const bool both{state == BothTaken || state == BothSwapped};
    const bool currentIn{state == CurrentTaken || both};
    const bool incomingIn{state == IncomingTaken || both};
    const QString number{QString::number(at)};
    looks.currentBands.append({.first = conflict.paneLine, .count = conflict.paneLines, .color = currentTint});
    looks.incomingBands.append({.first = conflict.paneLine, .count = conflict.paneLines, .color = incomingTint});
    looks.baseBands.append({.first = conflict.paneLine, .count = conflict.paneLines, .color = baseTint});
    looks.currentActions.append({
        .key = number,
        .text = currentIn ? tr("✓ Current Accepted") : tr("Accept Current"),
        .color = currentColor,
        .line = conflict.paneLine,
    });
    looks.incomingActions.append({
        .key = number,
        .text = incomingIn ? tr("✓ Incoming Accepted") : tr("Accept Incoming"),
        .color = incomingColor,
        .line = conflict.paneLine,
    });
    const TextBuffer &buffer{m_result.buffer()};
    const qsizetype first{buffer.lineAt(conflict.start)};
    if (conflict.end > conflict.start) {
        looks.resultBands.append(
            {.first = first, .count = buffer.lineAt(conflict.end - 1) - first + 1, .color = tintOf(state)}
        );
    }
    if (both) {
        looks.resultActions.append({
            .key = QStringLiteral("swap:") + number,
            .text = state == BothTaken ? tr("Incoming First") : tr("Current First"),
            .color = {},
            .line = first,
        });
    }
    if (state != Unresolved) {
        looks.resultActions.append(
            {.key = QStringLiteral("reset:") + number, .text = tr("Reset"), .color = {}, .line = first}
        );
    }
}

void Merge::decorate()
{
    QList<State> states;
    states.reserve(m_conflicts.size());
    Looks looks;
    for (qint32 at{0}; at < count(); ++at) {
        states.append(state(at));
        addLooks(looks, at, states.constLast());
    }
    m_current.decorations().setBands(std::move(looks.currentBands));
    m_current.decorations().setActions(std::move(looks.currentActions));
    m_incoming.decorations().setBands(std::move(looks.incomingBands));
    m_incoming.decorations().setActions(std::move(looks.incomingActions));
    m_base.decorations().setBands(std::move(looks.baseBands));
    m_result.decorations().setBands(std::move(looks.resultBands));
    m_result.decorations().setActions(std::move(looks.resultActions));
    for (TextDocument *const document : {&m_current, &m_incoming, &m_base, &m_result}) {
        emit document->decorationsChanged();
    }
    const qint32 remaining{static_cast<qint32>(std::ranges::count(states, Unresolved))};
    if (states != m_states || remaining != m_remaining) {
        m_states = std::move(states);
        m_remaining = remaining;
        emit statesChanged();
    }
}

} // namespace kode
