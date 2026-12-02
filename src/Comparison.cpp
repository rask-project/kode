#include "Comparison.h"

#include "format/TextDiff.h"

#include <QFuture>
#include <QPointer>
#include <QPromise>
#include <QThreadPool>

#include <algorithm>

namespace kode
{

namespace
{

// Tints over both appearances: the gutter marks' red and green, a faint gray where a side has no line.
const QColor removedTint{0xf8, 0x51, 0x49, 0x38};
const QColor addedTint{0x3f, 0xb9, 0x50, 0x38};
const QColor fillerTint{0x80, 0x80, 0x80, 0x1c};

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

} // namespace

Comparison::Comparison(QObject *parent) : QObject{parent}
{
    m_before.setReadOnly(true);
    m_after.setReadOnly(true);
}

Comparison::Sides Comparison::align(const QString &before, const QString &after)
{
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
        changes.append(static_cast<qint32>(left.lines.size()));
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
    m_titles = titles;
    m_ready = 0U;
    const quint64 generation{++m_generation};
    emit changed();
    QPromise<Sides> promise;
    QFuture<Sides> future{promise.future()};
    QThreadPool::globalInstance()->start([promise = std::move(promise), before, after]() mutable {
        promise.start();
        promise.addResult(align(before, after));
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
    m_before.setLineNumbers(std::move(sides.beforeNumbers));
    m_after.setLineNumbers(std::move(sides.afterNumbers));
    m_before.setText(sides.before);
    m_after.setText(sides.after);
    m_before.decorations().setBands(std::move(sides.beforeBands));
    m_after.decorations().setBands(std::move(sides.afterBands));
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
