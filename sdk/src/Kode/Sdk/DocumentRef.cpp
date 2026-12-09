#include "DocumentRef.h"

#include "Host.h"

#include <QPointer>
#include <QVariantMap>

#include <algorithm>

namespace kode::sdk
{

class DocumentRefPrivate
{
public:
    DocumentRefPrivate(Host &host, quint64 id) : host{&host}, id{id} {}

    [[nodiscard]] Host::DocumentState state() const { return host->documentState(id); }

    // The host owns the Workspace, which owns this: it outlives it.
    QPointer<Host> host;
    quint64 id{0};
    qint64 version{0};
};

DocumentRef::DocumentRef(Host &host, quint64 id, QObject *parent)
    : QObject{parent}
    , d{std::make_unique<DocumentRefPrivate>(host, id)}
{}

DocumentRef::~DocumentRef() = default;

quint64 DocumentRef::id() const noexcept
{
    return d->id;
}

QUrl DocumentRef::url() const
{
    return d->state().url;
}

QString DocumentRef::name() const
{
    return d->state().name;
}

QString DocumentRef::syntax() const
{
    return d->state().syntax;
}

bool DocumentRef::modified() const
{
    return (d->state().flags & Host::DocumentState::Modified) != 0U;
}

bool DocumentRef::loading() const
{
    return (d->state().flags & Host::DocumentState::Loading) != 0U;
}

bool DocumentRef::remote() const
{
    return d->state().url.scheme() == QLatin1String("ssh");
}

qint64 DocumentRef::version() const noexcept
{
    return d->version;
}

qint64 DocumentRef::length() const
{
    return d->host->length(d->id);
}

qint64 DocumentRef::lineCount() const
{
    return d->host->lineCount(d->id);
}

QString DocumentRef::text() const
{
    return d->host->text(d->id, 0, length());
}

QString DocumentRef::textRange(qint64 position, qint64 count) const
{
    const qint64 size{length()};
    const qint64 start{std::clamp<qint64>(position, 0, size)};
    return d->host->text(d->id, start, std::clamp<qint64>(count, 0, size - start));
}

qint64 DocumentRef::lineAt(qint64 position) const
{
    return d->host->lineAt(d->id, std::clamp(position, qint64{0}, length()));
}

qint64 DocumentRef::lineStart(qint64 line) const
{
    return d->host->lineStart(d->id, std::clamp(line, qint64{0}, std::max(qint64{0}, lineCount() - 1)));
}

QList<Problem> DocumentRef::problems() const
{
    return d->host->problems(d->id);
}

QString DocumentRef::line(qint64 line) const
{
    if (line < 0 || line >= lineCount()) {
        return {};
    }
    return d->host->line(d->id, line);
}

bool DocumentRef::applyEdits(const QList<Edit> &edits, qint64 version)
{
    if (version != d->version || edits.isEmpty()) {
        return false;
    }
    QList<Edit> sorted{edits};
    std::ranges::sort(sorted, {}, &Edit::position);
    const qint64 size{length()};
    const bool fits{std::ranges::all_of(sorted, [size](const Edit &edit) {
        return edit.position >= 0 && edit.count >= 0 && edit.position + edit.count <= size;
    })};
    const bool apart{std::ranges::adjacent_find(sorted, [](const Edit &before, const Edit &after) {
                         return before.position + before.count > after.position;
                     }) == sorted.end()};
    if (!fits || !apart) {
        return false;
    }
    return d->host->applyEdits(d->id, sorted);
}

bool DocumentRef::applyEdits(const QVariantList &edits, qint64 version)
{
    QList<Edit> made;
    made.reserve(edits.size());
    for (const QVariant &value : edits) {
        const QVariantMap edit{value.toMap()};
        made.emplace_back(Edit{
            .position = edit.value(QStringLiteral("position")).toLongLong(),
            .count = edit.value(QStringLiteral("count")).toLongLong(),
            .text = edit.value(QStringLiteral("text")).toString(),
        });
    }
    return applyEdits(made, version);
}

bool DocumentRef::save()
{
    return d->host->save(d->id);
}

void DocumentRef::setMarks(const QList<LineMark> &marks, QObject *tip)
{
    d->host->setMarks(d->id, marks, tip);
}

void DocumentRef::setLabels(
    const QList<LineLabel> &labels,
    const QList<LabelRun> &runs,
    qint64 editedLabel,
    QObject *tip
)
{
    d->host->setLabels(d->id, labels, runs, editedLabel, tip);
}

void DocumentRef::setBands(const QList<LineBand> &bands)
{
    d->host->setBands(d->id, bands);
}

void DocumentRef::setActions(const QList<LineAction> &actions)
{
    d->host->setActions(d->id, actions);
}

bool DocumentRef::labelColumn() const
{
    return d->host->labelColumn(d->id);
}

void DocumentRef::setLabelColumn(bool shown)
{
    if (shown == labelColumn()) {
        return;
    }
    d->host->setLabelColumn(d->id, shown);
    emit labelColumnChanged();
}

void DocumentRef::noteEdited()
{
    ++d->version;
    emit changed();
}

void DocumentRef::noteStateChanged()
{
    emit stateChanged();
}

} // namespace kode::sdk
