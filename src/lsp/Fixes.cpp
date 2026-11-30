#include "Fixes.h"

#include "Document.h"
#include "LanguageServers.h"
#include "Protocol.h"
#include "TextBuffer.h"

#include <QHash>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::lsp
{

namespace
{

// A problem's text as the list shows it: clangd's note about its fix is the list's subject.
QString plainMessage(const QString &message)
{
    QString first{message.section(u'\n', 0, 0)};
    for (const QString &suffix : {u" (fix available): ⌥↩"_s, u" (fix available)"_s}) {
        if (first.endsWith(suffix)) {
            first.chop(suffix.size());
            break;
        }
    }
    return first;
}

QList<TextDocument::Change> changesIn(const TextBuffer &buffer, const QJsonArray &edits)
{
    QList<TextDocument::Change> changes;
    changes.reserve(edits.size());
    std::ranges::transform(edits, std::back_inserter(changes), [&buffer](const QJsonValue &edit) {
        const qsizetype from{positionIn(buffer, edit[u"range"_s][u"start"_s])};
        const qsizetype to{positionIn(buffer, edit[u"range"_s][u"end"_s])};
        return TextDocument::Change{
            .range = {.position = from, .count = std::max(qsizetype{0}, to - from)},
            .text = edit[u"newText"_s].toString(),
        };
    });
    std::ranges::stable_sort(changes, {}, [](const TextDocument::Change &change) { return change.range.position; });
    return changes;
}

// A WorkspaceEdit by file: `changes`, or `documentChanges`' text edits.
QHash<QUrl, QJsonArray> editsByFile(const QJsonObject &edit)
{
    QHash<QUrl, QJsonArray> files;
    const QJsonObject changes{edit.value(u"changes"_s).toObject()};
    for (auto file{changes.begin()}; file != changes.end(); ++file) {
        files[QUrl{file.key()}] = file.value().toArray();
    }
    const QJsonArray documentChanges = edit.value(u"documentChanges"_s).toArray();
    for (const auto &change : documentChanges) {
        if (change[u"textDocument"_s].isObject()) {
            QJsonArray &edits{files[QUrl{change[u"textDocument"_s][u"uri"_s].toString()}]};
            for (const auto &one : change[u"edits"_s].toArray()) {
                edits.append(one);
            }
        }
    }
    return files;
}

} // namespace

Fixes::Fixes(QObject *parent) : QAbstractListModel(parent) {}

qint32 Fixes::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<qint32>(m_rows.size());
}

QVariant Fixes::data(const QModelIndex &index, qint32 role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) {
        return {};
    }
    const Row &row{m_rows.at(index.row())};
    const Group &group{m_groups.at(row.group)};
    if (row.item < 0) {
        const auto on{std::ranges::count_if(group.items, [this](qint32 item) { return m_checked.at(item); })};
        const Qt::CheckState state{
            on == 0 ? Qt::Unchecked : (on == group.items.size() ? Qt::Checked : Qt::PartiallyChecked)
        };
        switch (role) {
        case IsGroupRole:
            return true;
        case TitleRole:
            return group.code;
        case SourceRole:
            return group.source;
        case CountRole:
            return static_cast<qint32>(group.items.size());
        case CheckedRole:
            return static_cast<qint32>(state);
        default:
            return {};
        }
    }
    const Item &item{m_items.at(row.item)};
    switch (role) {
    case IsGroupRole:
        return false;
    case TitleRole:
        return item.title;
    case SourceRole:
        return item.source;
    case CountRole:
        return 1;
    case CheckedRole:
        return static_cast<qint32>(m_checked.at(row.item) ? Qt::Checked : Qt::Unchecked);
    case LineRole:
        return item.line;
    case BeforeRole:
        return item.before;
    case AfterRole:
        return item.after;
    case PositionRole:
        return item.position;
    default:
        return {};
    }
}

QHash<qint32, QByteArray> Fixes::roleNames() const
{
    return {
        {IsGroupRole, "isGroup"},
        {TitleRole, "title"},
        {SourceRole, "source"},
        {CountRole, "count"},
        {CheckedRole, "checked"},
        {LineRole, "line"},
        {BeforeRole, "before"},
        {AfterRole, "after"},
        {PositionRole, "position"},
    };
}

void Fixes::setDocument(Document *document)
{
    if (document == m_document) {
        return;
    }
    if (m_document != nullptr) {
        disconnect(m_document->textDocument(), nullptr, this, nullptr);
    }
    m_document = document;
    if (m_document != nullptr) {
        connect(m_document->textDocument(), &TextDocument::diagnosticsChanged, this, [this] {
            if (active()) {
                reload();
            }
        });
    }
    emit documentChanged();
    if (active()) {
        reload();
    }
}

void Fixes::setServers(LanguageServers *servers)
{
    if (servers == m_servers) {
        return;
    }
    m_servers = servers;
    emit serversChanged();
}

void Fixes::setActive(bool active)
{
    if (active == this->active()) {
        return;
    }
    m_flags = active ? (m_flags | Active) : (m_flags & ~Active);
    emit activeChanged();
    if (active) {
        reload();
    } else {
        ++m_request;
        setLoading(false);
        setItems({});
    }
}

qint32 Fixes::selectedCount() const
{
    return static_cast<qint32>(std::ranges::count(m_checked, true));
}

void Fixes::reload()
{
    ++m_request;
    setLoading(false);
    if (m_document == nullptr) {
        setItems({});
        return;
    }
    const QList<TextDocument::Diagnostic> &diagnostics{m_document->textDocument()->diagnostics()};
    const bool inlineFixes{std::ranges::any_of(diagnostics, [](const TextDocument::Diagnostic &diagnostic) {
        return !diagnostic.fixes.isEmpty();
    })};
    if (inlineFixes || diagnostics.isEmpty() || m_servers == nullptr) {
        readInline();
        return;
    }
    // A server that does not send them along: asked over the whole document.
    const qint64 request{m_request};
    const QPointer<Fixes> self{this};
    const bool asked{m_servers->requestFixes(m_document, [self, request](const QUrl &uri, const QJsonArray &actions) {
        if (self != nullptr && request == self->m_request) {
            self->setLoading(false);
            self->serverFixes(uri, actions);
        }
    })};
    setItems({});
    setLoading(asked);
}

void Fixes::readInline()
{
    const TextDocument &text{*m_document->textDocument()};
    QList<Item> items;
    for (const TextDocument::Diagnostic &diagnostic : text.diagnostics()) {
        if (diagnostic.fixes.isEmpty() || diagnostic.fixes.first().changes.isEmpty()) {
            continue;
        }
        // The first is the one the server prefers.
        Item item{
            .code = diagnostic.code,
            .source = diagnostic.source,
            .title = plainMessage(diagnostic.message),
            .before = {},
            .after = {},
            .changes = diagnostic.fixes.first().changes,
            .elsewhere = {},
            .position = diagnostic.start,
            .line = 0,
        };
        describe(item);
        items.append(std::move(item));
    }
    setItems(std::move(items));
}

void Fixes::serverFixes(const QUrl &uri, const QJsonArray &actions)
{
    if (m_document == nullptr) {
        return;
    }
    const TextBuffer &buffer{m_document->textDocument()->buffer()};
    QList<Item> items;
    for (const auto &action : actions) {
        const QString kind{action[u"kind"_s].toString()};
        const bool fixAll{kind.startsWith(u"source.fixAll"_s)};
        // A bare command, or an action without an edit, is Quick Fix's: made alone.
        if (!action[u"edit"_s].isObject() || action[u"command"_s].isObject() || (!fixAll && kind != u"quickfix"_s)) {
            continue;
        }
        QHash<QUrl, QJsonArray> files{editsByFile(action[u"edit"_s].toObject())};
        const QList<TextDocument::Change> changes{changesIn(buffer, files.take(uri))};
        QJsonObject elsewhere;
        for (auto file{files.cbegin()}; file != files.cend(); ++file) {
            elsewhere.insert(file.key().toString(), file.value());
        }
        if (changes.isEmpty() && elsewhere.isEmpty()) {
            continue;
        }
        const QJsonValue diagnostic{action[u"diagnostics"_s][0]};
        Item item{
            .code = fixAll ? tr("Fix all auto-fixable problems") : diagnostic[u"code"_s].toVariant().toString(),
            .source = diagnostic[u"source"_s].toString(),
            .title = fixAll ? action[u"title"_s].toString() : plainMessage(diagnostic[u"message"_s].toString()),
            .before = {},
            .after = {},
            .changes = changes,
            .elsewhere = elsewhere.isEmpty() ? QJsonObject{} : QJsonObject{{u"changes"_s, elsewhere}},
            .position = changes.isEmpty() ? 0 : changes.first().range.position,
            .line = 0,
        };
        describe(item);
        items.append(std::move(item));
    }
    setItems(std::move(items));
}

void Fixes::describe(Item &item) const
{
    const TextBuffer &buffer{m_document->textDocument()->buffer()};
    const qsizetype at{item.changes.isEmpty() ? item.position : item.changes.first().range.position};
    item.line = buffer.lineAt(std::clamp(at, qsizetype{0}, buffer.length()));
    const qsizetype start{buffer.lineStart(item.line)};
    const qsizetype length{buffer.lineLength(item.line)};
    item.before = buffer.text(start, length);
    // That line as the fix leaves it: its changes on the line, from the last.
    QString after{item.before};
    for (const TextDocument::Change &change : item.changes | std::views::reverse) {
        const qsizetype from{change.range.position - start};
        if (from >= 0 && from + change.range.count <= length) {
            after.replace(from, change.range.count, change.text);
        }
    }
    item.after = after.replace(u'\n', u" ⏎ "_s).trimmed();
    item.before = item.before.trimmed();
}

void Fixes::setItems(QList<Item> items)
{
    std::ranges::stable_sort(items, {}, &Item::position);
    beginResetModel();
    m_items = std::move(items);
    m_checked.clear();
    m_groups.clear();
    m_rows.clear();
    QHash<QString, qint32> groupOf;
    for (qint32 index{0}; index < m_items.size(); ++index) {
        const Item &item{m_items.at(index)};
        const QString name{!item.code.isEmpty() ? item.code : (!item.source.isEmpty() ? item.source : tr("Other"))};
        auto group{groupOf.find(name)};
        if (group == groupOf.end()) {
            group = groupOf.insert(name, static_cast<qint32>(m_groups.size()));
            m_groups.append({.code = name, .source = item.source, .items = {}});
        }
        m_groups[*group].items.append(index);
        m_checked.append(!m_off.contains(name));
    }
    for (qint32 group{0}; group < m_groups.size(); ++group) {
        m_rows.append({.group = group, .item = -1});
        for (const qint32 item : std::as_const(m_groups.at(group).items)) {
            m_rows.append({.group = group, .item = item});
        }
    }
    endResetModel();
    selectionMade();
}

void Fixes::toggle(qint32 row)
{
    if (row < 0 || row >= m_rows.size()) {
        return;
    }
    const Row &chosen{m_rows.at(row)};
    const Group &group{m_groups.at(chosen.group)};
    if (chosen.item >= 0) {
        m_checked[chosen.item] = !m_checked.at(chosen.item);
    } else {
        const bool all{std::ranges::all_of(group.items, [this](qint32 item) { return m_checked.at(item); })};
        for (const qint32 item : group.items) {
            m_checked[item] = !all;
        }
        if (all) {
            m_off.insert(group.code);
        } else {
            m_off.remove(group.code);
        }
    }
    // The group's row and its fixes'.
    const auto first{std::ranges::find_if(m_rows, [&chosen](const Row &each) { return each.group == chosen.group; })};
    const auto firstRow{static_cast<qint32>(first - m_rows.begin())};
    emit dataChanged(index(firstRow), index(firstRow + static_cast<qint32>(group.items.size())), {CheckedRole});
    selectionMade();
}

Fixes::Taken Fixes::taken() const
{
    Taken taken;
    // Disjoint, sorted by start: so are their ends.
    QList<std::pair<qsizetype, qsizetype>> spans;
    for (qint32 index{0}; index < m_items.size(); ++index) {
        if (!m_checked.at(index)) {
            continue;
        }
        const QList<TextDocument::Change> &changes{m_items.at(index).changes};
        // Touching counts: two insertions at one place have no order.
        const bool overlaps{std::ranges::any_of(changes, [&spans](const TextDocument::Change &change) {
            const qsizetype end{change.range.position + change.range.count};
            const auto after{std::ranges::lower_bound(spans, change.range.position, {}, [](const auto &span) {
                return span.second;
            })};
            return after != spans.end() && after->first <= end;
        })};
        if (overlaps) {
            ++taken.left;
            continue;
        }
        taken.items.append(index);
        for (const TextDocument::Change &change : changes) {
            const std::pair<qsizetype, qsizetype> span{
                change.range.position,
                change.range.position + change.range.count
            };
            spans.insert(std::ranges::lower_bound(spans, span), span);
        }
    }
    return taken;
}

void Fixes::apply()
{
    if (m_document == nullptr) {
        return;
    }
    const Taken chosen{taken()};
    QList<TextDocument::Change> changes;
    for (const qint32 index : chosen.items) {
        const Item &item{m_items.at(index)};
        changes.append(item.changes);
        if (!item.elsewhere.isEmpty() && m_servers != nullptr) {
            m_servers->applyEditFor(m_document, item.elsewhere);
        }
    }
    std::ranges::stable_sort(changes, {}, [](const TextDocument::Change &change) { return change.range.position; });
    TextDocument *const text{m_document->textDocument()};
    if (!changes.isEmpty()) {
        text->replaceEach(changes, text->place().caret);
    }
    // The fixes made are stale until the server publishes again.
    ++m_request;
    setItems({});
    setLoading(!changes.isEmpty() && active());
}

void Fixes::selectionMade()
{
    m_overlapping = static_cast<qint32>(taken().left);
    emit selectionChanged();
}

void Fixes::setLoading(bool loading)
{
    if (loading == this->loading()) {
        return;
    }
    m_flags = loading ? (m_flags | Loading) : (m_flags & ~Loading);
    emit loadingChanged();
}

} // namespace kode::lsp
