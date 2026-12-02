#include "TextDiff.h"

#include <QHashFunctions>

#include <algorithm>
#include <optional>
#include <ranges>
#include <utility>

namespace kode::format
{

namespace
{

// A text's lines, each with its '\n' (the last may have none), and where each starts.
struct Lines {
    QList<QStringView> text;
    QList<size_t> hashes;
    QList<qsizetype> starts;
};

Lines splitLines(QStringView text)
{
    Lines lines;
    qsizetype start{0};
    while (start < text.size()) {
        const qsizetype newline{text.indexOf(u'\n', start)};
        const qsizetype end{newline < 0 ? text.size() : newline + 1};
        lines.text.append(text.sliced(start, end - start));
        lines.starts.append(start);
        start = end;
    }
    lines.starts.append(text.size());
    lines.hashes.reserve(lines.text.size());
    std::ranges::transform(lines.text, std::back_inserter(lines.hashes), [](QStringView line) { return qHash(line); });
    return lines;
}

bool same(const Lines &a, qsizetype i, const Lines &b, qsizetype j)
{
    return a.hashes.at(i) == b.hashes.at(j) && a.text.at(i) == b.text.at(j);
}

// A line of `before` matched with one of `after`.
struct Match {
    qsizetype before{0};
    qsizetype after{0};
};

// Myers' greedy search: for each number of edits d, the furthest x on each
// diagonal k (trace[d][k + d]); nothing when more than `maxEdits` are needed.
std::optional<QList<QList<qsizetype>>> search(const Lines &a, const Lines &b, qsizetype maxEdits)
{
    const qsizetype n{a.text.size()};
    const qsizetype m{b.text.size()};
    QList<QList<qsizetype>> trace;
    QList<qsizetype> previous{0, 0};
    for (qsizetype d{0}; d <= std::min(maxEdits, n + m); ++d) {
        QList<qsizetype> furthest((2 * d) + 1);
        // previous holds diagonals -(d-1)..d-1 at index k + d - 1 (for d = 0, a start of x = 0 at k = 1).
        const auto at{[&previous, d](qsizetype k) { return previous.at(d == 0 ? 1 : k + d - 1); }};
        for (qsizetype k{-d}; k <= d; k += 2) {
            const bool down{k == -d || (k != d && at(k - 1) < at(k + 1))};
            qsizetype x{d == 0 ? 0 : (down ? at(k + 1) : at(k - 1) + 1)};
            qsizetype y{x - k};
            while (x < n && y < m && same(a, x, b, y)) {
                ++x;
                ++y;
            }
            furthest[k + d] = x;
            if (x >= n && y >= m) {
                trace.append(std::move(furthest));
                return trace;
            }
        }
        trace.append(furthest);
        previous = std::move(furthest);
    }
    return std::nullopt;
}

// The matched lines, in order, walking the trace back from the end.
QList<Match> matches(const QList<QList<qsizetype>> &trace, qsizetype n, qsizetype m)
{
    QList<Match> found;
    qsizetype x{n};
    qsizetype y{m};
    for (qsizetype d{trace.size() - 1}; d >= 0; --d) {
        const qsizetype k{x - y};
        qsizetype startX{0};
        if (d > 0) {
            const QList<qsizetype> &before{trace.at(d - 1)};
            const auto at{[&before, d](qsizetype diagonal) { return before.at(diagonal + d - 1); }};
            const bool down{k == -d || (k != d && at(k - 1) < at(k + 1))};
            const qsizetype previousK{down ? k + 1 : k - 1};
            const qsizetype previousX{at(previousK)};
            startX = down ? previousX : previousX + 1;
            while (x > startX) {
                --x;
                --y;
                found.append({.before = x, .after = y});
            }
            x = previousX;
            y = previousX - previousK;
            continue;
        }
        while (x > startX) {
            --x;
            --y;
            found.append({.before = x, .after = y});
        }
    }
    std::ranges::reverse(found);
    return found;
}

// Lines [fromA, toA) of `a` replaced by lines [fromB, toB) of `b`, narrowed
// to the characters that differ; nothing when they are the same.
std::optional<TextDocument::Change>
change(QStringView before, QStringView after, const Lines &a, const Lines &b, Match from, Match to)
{
    QStringView removed{before.sliced(a.starts.at(from.before), a.starts.at(to.before) - a.starts.at(from.before))};
    QStringView inserted{after.sliced(b.starts.at(from.after), b.starts.at(to.after) - b.starts.at(from.after))};
    const auto prefix{std::ranges::mismatch(removed, inserted)};
    const qsizetype common{prefix.in1 - removed.begin()};
    removed = removed.sliced(common);
    inserted = inserted.sliced(common);
    const auto suffix{std::ranges::mismatch(removed | std::views::reverse, inserted | std::views::reverse)};
    const qsizetype tail{suffix.in1 - (removed | std::views::reverse).begin()};
    removed.chop(tail);
    inserted.chop(tail);
    if (removed.isEmpty() && inserted.isEmpty()) {
        return std::nullopt;
    }
    return TextDocument::Change{
        .range = {.position = a.starts.at(from.before) + common, .count = removed.size()},
        .text = inserted.toString(),
    };
}

// Too many edits: everything between the common first and last lines.
QList<Match> commonEnds(const Lines &a, const Lines &b)
{
    const qsizetype n{a.text.size()};
    const qsizetype m{b.text.size()};
    qsizetype head{0};
    while (head < n && head < m && same(a, head, b, head)) {
        ++head;
    }
    qsizetype tail{0};
    while (tail < n - head && tail < m - head && same(a, n - 1 - tail, b, m - 1 - tail)) {
        ++tail;
    }
    QList<Match> found;
    found.reserve(head + tail);
    for (qsizetype i{0}; i < head; ++i) {
        found.append({.before = i, .after = i});
    }
    for (qsizetype i{tail}; i > 0; --i) {
        found.append({.before = n - i, .after = m - i});
    }
    return found;
}

// The matched lines, the ends of both texts last: the lines after the last match are compared too.
QList<Match> matchedLines(const Lines &a, const Lines &b, qsizetype maxEdits)
{
    const std::optional<QList<QList<qsizetype>>> trace{search(a, b, maxEdits)};
    QList<Match> matched{trace ? matches(*trace, a.text.size(), b.text.size()) : commonEnds(a, b)};
    matched.append({.before = a.text.size(), .after = b.text.size()});
    return matched;
}

} // namespace

QList<LineChange> lineDiff(QStringView before, QStringView after, qsizetype maxEdits)
{
    if (before == after) {
        return {};
    }
    const Lines a{splitLines(before)};
    const Lines b{splitLines(after)};
    QList<LineChange> changes;
    Match next{};
    for (const Match &match : matchedLines(a, b, maxEdits)) {
        if (match.before > next.before || match.after > next.after) {
            changes.append({
                .before = next.before,
                .beforeCount = match.before - next.before,
                .after = next.after,
                .afterCount = match.after - next.after,
            });
        }
        next = {.before = match.before + 1, .after = match.after + 1};
    }
    return changes;
}

QList<TextDocument::Change> textDiff(QStringView before, QStringView after, qsizetype maxEdits)
{
    if (before == after) {
        return {};
    }
    const Lines a{splitLines(before)};
    const Lines b{splitLines(after)};
    const QList<Match> matched{matchedLines(a, b, maxEdits)};
    QList<TextDocument::Change> changes;
    Match next{};
    for (const Match &match : std::as_const(matched)) {
        if (match.before > next.before || match.after > next.after) {
            if (std::optional<TextDocument::Change> made{change(before, after, a, b, next, match)}) {
                changes.append(std::move(*made));
            }
        }
        next = {.before = match.before + 1, .after = match.after + 1};
    }
    return changes;
}

} // namespace kode::format
