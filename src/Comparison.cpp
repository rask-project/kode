#include "Comparison.h"

#include "format/TextDiff.h"

#include <QFuture>
#include <QPointer>
#include <QPromise>
#include <QThreadPool>

#include <algorithm>
#include <ranges>

namespace kode
{

namespace
{

// Tints over both appearances: the gutter marks' red and green, a faint gray where a side has no line.
const QColor removedTint{0xf8, 0x51, 0x49, 0x38};
const QColor addedTint{0x3f, 0xb9, 0x50, 0x38};
const QColor fillerTint{0x80, 0x80, 0x80, 0x1c};
// A changed word, over its line's tint.
const QColor removedWordTint{0xf8, 0x51, 0x49, 0x60};
const QColor addedWordTint{0x3f, 0xb9, 0x50, 0x60};
// Lines with more tokens than this between them are tinted whole.
constexpr qsizetype maxTokenPairs{160'000};

enum class TokenKind : quint8 {
    Word,
    Space,
    Other
};

[[nodiscard]] TokenKind kindOf(QChar c) noexcept
{
    if (c.isLetterOrNumber() || c == u'_') {
        return TokenKind::Word;
    }
    return c.isSpace() ? TokenKind::Space : TokenKind::Other;
}

// A line's tokens: a word, a run of spaces, any other character alone.
[[nodiscard]] QList<QStringView> tokensOf(QStringView line)
{
    QList<QStringView> tokens;
    auto start{line.begin()};
    while (start != line.end()) {
        const TokenKind kind{kindOf(*start)};
        const auto end{
            kind == TokenKind::Other
                ? start + 1
                : std::ranges::find_if(start + 1, line.end(), [kind](QChar c) { return kindOf(c) != kind; })
        };
        tokens.append(QStringView{start, end});
        start = end;
    }
    return tokens;
}

// Which tokens of each side the other has too, in order (their longest common subsequence).
struct Common {
    QList<bool> before;
    QList<bool> after;
};

[[nodiscard]] Common commonTokens(const QList<QStringView> &a, const QList<QStringView> &b)
{
    const qsizetype width{b.size() + 1};
    QList<qint32> table((a.size() + 1) * width, 0);
    for (qsizetype i{a.size() - 1}; i >= 0; --i) {
        for (qsizetype j{b.size() - 1}; j >= 0; --j) {
            table[(i * width) + j] = a.at(i) == b.at(j)
                                         ? table.at(((i + 1) * width) + j + 1) + 1
                                         : std::max(table.at(((i + 1) * width) + j), table.at((i * width) + j + 1));
        }
    }
    Common common{.before = QList<bool>(a.size(), false), .after = QList<bool>(b.size(), false)};
    qsizetype i{0};
    qsizetype j{0};
    while (i < a.size() && j < b.size()) {
        if (a.at(i) == b.at(j)) {
            common.before[i++] = true;
            common.after[j++] = true;
        } else if (table.at(((i + 1) * width) + j) >= table.at((i * width) + j + 1)) {
            ++i;
        } else {
            ++j;
        }
    }
    return common;
}

// The runs of tokens not in common, as spans of `line` (blank ones left out).
void appendSpans(
    QList<Decorations::Span> &spans,
    qsizetype line,
    QStringView text,
    const QList<QStringView> &tokens,
    const QList<bool> &common,
    const QColor &tint
)
{
    qsizetype index{0};
    while (index < tokens.size()) {
        if (common.at(index)) {
            ++index;
            continue;
        }
        const qsizetype first{index};
        while (index < tokens.size() && !common.at(index)) {
            ++index;
        }
        const qsizetype start{tokens.at(first).data() - text.data()};
        const qsizetype end{tokens.at(index - 1).data() + tokens.at(index - 1).size() - text.data()};
        if (!text.sliced(start, end - start).trimmed().isEmpty()) {
            spans.append({.line = line, .start = start, .length = end - start, .color = tint});
        }
    }
}

// A text's lines without their '\n' (a last empty one after a final '\n' left out).
[[nodiscard]] QList<QStringView> linesOf(const QString &text)
{
    QList<QStringView> lines;
    const QStringView view{text};
    qsizetype start{0};
    while (start < view.size()) {
        const qsizetype end{view.indexOf(u'\n', start)};
        if (end < 0) {
            lines.append(view.sliced(start));
            break;
        }
        lines.append(view.sliced(start, end - start));
        start = end + 1;
    }
    return lines;
}

// One side being built: its lines, their numbers and tints.
struct Side {
    QStringList lines;
    QList<qint32> numbers;
    QList<Decorations::Band> bands;
    QList<Decorations::Span> spans;

    void add(QStringView line, qsizetype number)
    {
        lines.append(line.toString());
        numbers.append(static_cast<qint32>(number + 1));
    }
    // `count` lines from `first` of `source`, tinted with `tint`.
    void addTinted(const QList<QStringView> &source, qsizetype first, qsizetype count, const QColor &tint)
    {
        if (count > 0) {
            bands.append({.first = lines.size(), .count = count, .color = tint});
        }
        for (qsizetype line{first}; line < first + count; ++line) {
            add(source.at(line), line);
        }
    }
    void addFiller(qsizetype count)
    {
        if (count <= 0) {
            return;
        }
        bands.append({.first = lines.size(), .count = count, .color = fillerTint});
        for (qsizetype line{0}; line < count; ++line) {
            lines.append(QString{});
            numbers.append(0);
        }
    }
};

// The words that changed between a removed line and the added one beside it
// (`beforeLine`, `afterLine` on their sides); none when they share no word.
void markWords(
    QStringView before,
    QStringView after,
    qsizetype beforeLine,
    qsizetype afterLine,
    Side &left,
    Side &right
)
{
    const QList<QStringView> a{tokensOf(before)};
    const QList<QStringView> b{tokensOf(after)};
    if (a.size() * b.size() > maxTokenPairs) {
        return;
    }
    const Common common{commonTokens(a, b)};
    const bool shared{std::ranges::any_of(std::views::iota(qsizetype{0}, a.size()), [&](qsizetype index) {
        return common.before.at(index) && kindOf(a.at(index).front()) == TokenKind::Word;
    })};
    if (!shared) {
        return;
    }
    appendSpans(left.spans, beforeLine, before, a, common.before, removedWordTint);
    appendSpans(right.spans, afterLine, after, b, common.after, addedWordTint);
}

// One text: the lines kept, each change's removed lines then its added ones.
[[nodiscard]] Comparison::Sides unifiedSides(const QString &before, const QString &after)
{
    const QList<QStringView> a{linesOf(before)};
    const QList<QStringView> b{linesOf(after)};
    Side one;
    QList<qint32> changes;
    qsizetype nextB{0};
    const auto same{[&](qsizetype untilB) {
        for (; nextB < untilB; ++nextB) {
            one.add(b.at(nextB), nextB);
        }
    }};
    for (const format::LineChange &change : format::lineDiff(before, after)) {
        const qsizetype removed{std::min(change.beforeCount, a.size() - change.before)};
        const qsizetype added{std::min(change.afterCount, b.size() - change.after)};
        same(std::min(change.after, b.size()));
        if (removed <= 0 && added <= 0) {
            continue;
        }
        const qsizetype at{one.lines.size()};
        changes.append(static_cast<qint32>(at));
        for (qsizetype pair{0}; pair < std::min(removed, added); ++pair) {
            markWords(a.at(change.before + pair), b.at(change.after + pair), at + pair, at + removed + pair, one, one);
        }
        one.addTinted(a, change.before, removed, removedTint);
        // Removed lines go unnumbered: the numbers are the after side's.
        std::fill(one.numbers.end() - removed, one.numbers.end(), 0);
        one.addTinted(b, change.after, added, addedTint);
        nextB = change.after + added;
    }
    same(b.size());
    std::ranges::stable_sort(one.spans, {}, &Decorations::Span::line);
    return Comparison::Sides{
        .after = one.lines.join(u'\n'),
        .afterNumbers = std::move(one.numbers),
        .afterBands = std::move(one.bands),
        .afterSpans = std::move(one.spans),
        .changes = std::move(changes),
    };
}

} // namespace

Comparison::Comparison(QObject *parent) : QObject{parent}
{
    m_before.setReadOnly(true);
    m_after.setReadOnly(true);
    m_unified.setReadOnly(true);
}

Comparison::Sides Comparison::align(const QString &before, const QString &after, bool unified)
{
    if (unified) {
        return unifiedSides(before, after);
    }
    const QList<QStringView> a{linesOf(before)};
    const QList<QStringView> b{linesOf(after)};
    Side left;
    Side right;
    QList<qint32> changes;
    qsizetype nextA{0};
    qsizetype nextB{0};
    const auto same{[&](qsizetype untilA) {
        for (; nextA < untilA && nextB < b.size(); ++nextA, ++nextB) {
            left.add(a.at(nextA), nextA);
            right.add(b.at(nextB), nextB);
        }
    }};
    for (const format::LineChange &change : format::lineDiff(before, after)) {
        // A text's last line differs by its '\n' alone: past the lines read here.
        const qsizetype removed{std::min(change.beforeCount, a.size() - change.before)};
        const qsizetype added{std::min(change.afterCount, b.size() - change.after)};
        same(change.before);
        if (removed <= 0 && added <= 0) {
            continue;
        }
        const qsizetype at{left.lines.size()};
        changes.append(static_cast<qint32>(at));
        for (qsizetype pair{0}; pair < std::min(removed, added); ++pair) {
            markWords(a.at(change.before + pair), b.at(change.after + pair), at + pair, at + pair, left, right);
        }
        left.addTinted(a, change.before, removed, removedTint);
        right.addTinted(b, change.after, added, addedTint);
        left.addFiller(added - removed);
        right.addFiller(removed - added);
        nextA = change.before + removed;
        nextB = change.after + added;
    }
    same(a.size());
    return Sides{
        .before = left.lines.join(u'\n'),
        .after = right.lines.join(u'\n'),
        .beforeNumbers = std::move(left.numbers),
        .afterNumbers = std::move(right.numbers),
        .beforeBands = std::move(left.bands),
        .afterBands = std::move(right.bands),
        .beforeSpans = std::move(left.spans),
        .afterSpans = std::move(right.spans),
        .changes = std::move(changes),
    };
}

void Comparison::setTexts(
    const QString &fileName,
    const QString &before,
    const QString &after,
    const QStringList &titles
)
{
    m_before.detectSyntax(fileName);
    m_after.detectSyntax(fileName);
    m_unified.detectSyntax(fileName);
    m_titles = titles;
    m_beforeText = before;
    m_afterText = after;
    compare();
}

void Comparison::setUnified(bool unified)
{
    if (this->unified() == unified) {
        return;
    }
    m_unifiedShown = unified ? 1U : 0U;
    compare();
}

void Comparison::compare()
{
    m_ready = 0U;
    const quint64 generation{++m_generation};
    emit changed();
    QPromise<Sides> promise;
    QFuture<Sides> future{promise.future()};
    QThreadPool::globalInstance()->start([promise = std::move(promise),
                                          before = m_beforeText,
                                          after = m_afterText,
                                          unified = quint64{m_unifiedShown}]() mutable {
        promise.start();
        promise.addResult(align(before, after, unified != 0U));
        promise.finish();
    });
    future.then(this, [this, generation](Sides sides) {
        if (generation == m_generation) {
            show(std::move(sides));
        }
    });
}

void Comparison::show(Sides sides)
{
    // Only the documents shown hold text.
    if (unified()) {
        m_before.setText({});
        m_after.setText({});
        m_unified.setLineNumbers(std::move(sides.afterNumbers));
        m_unified.setText(sides.after);
        m_unified.decorations().setBands(std::move(sides.afterBands));
        m_unified.decorations().setSpans(std::move(sides.afterSpans));
        emit m_unified.decorationsChanged();
        m_changes = std::move(sides.changes);
        m_ready = 1U;
        emit changed();
        return;
    }
    m_unified.setText({});
    m_before.setLineNumbers(std::move(sides.beforeNumbers));
    m_after.setLineNumbers(std::move(sides.afterNumbers));
    m_before.setText(sides.before);
    m_after.setText(sides.after);
    m_before.decorations().setBands(std::move(sides.beforeBands));
    m_after.decorations().setBands(std::move(sides.afterBands));
    m_before.decorations().setSpans(std::move(sides.beforeSpans));
    m_after.decorations().setSpans(std::move(sides.afterSpans));
    emit m_before.decorationsChanged();
    emit m_after.decorationsChanged();
    m_changes = std::move(sides.changes);
    m_ready = 1U;
    emit changed();
}

qint32 Comparison::changeFrom(qint32 line, bool forward) const
{
    if (m_changes.isEmpty()) {
        return -1;
    }
    if (forward) {
        const auto next{std::ranges::upper_bound(m_changes, line)};
        return next != m_changes.end() ? *next : m_changes.constFirst();
    }
    const auto next{std::ranges::lower_bound(m_changes, line)};
    return next != m_changes.begin() ? *std::prev(next) : m_changes.constLast();
}

} // namespace kode
