#include "Fixes.h"

#include "Document.h"
#include "LanguageServers.h"
#include "Protocol.h"
#include "TextBuffer.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>

#include <algorithm>
#include <tuple>

using namespace Qt::StringLiterals;

namespace kode::lsp
{

namespace
{

// `file`'s path in `folder` (a host's file too: named by its URL, as the folder).
QString relativeIn(const QString &folder, const QString &file)
{
    return file.startsWith(folder) ? file.sliced(folder.size()) : QDir{folder}.relativeFilePath(file);
}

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

QList<Fixes::Span> Fixes::spansOf(const Item &item)
{
    QList<Span> spans;
    for (const TextDocument::Change &change : item.changes) {
        spans.append({.file = {}, .start = change.range.position, .end = change.range.position + change.range.count});
    }
    for (const lint::FileEdit &edit : item.edits) {
        spans.append({.file = edit.file, .start = edit.start, .end = edit.start + edit.count});
    }
    return spans;
}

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
        const auto fixable{std::ranges::count_if(group.items, [this](qint32 item) {
            return m_items.at(item).fixable();
        })};
        const Qt::CheckState state{on == 0 ? Qt::Unchecked : (on == fixable ? Qt::Checked : Qt::PartiallyChecked)};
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
        case FixableRole:
            return fixable > 0;
        case CollapsedRole:
            return !m_expanded.contains(group.code);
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
    case FixableRole:
        return item.fixable();
    case ColumnRole:
        return item.column;
    case FileRole:
        return m_linters != nullptr && !item.file.isEmpty() ? relativeIn(m_folderPath, item.file) : QString{};
    case FileUrlRole:
        return item.file.isEmpty()                ? (m_document != nullptr ? m_document->fileUrl() : QUrl{})
               : lint::Linters::onHost(item.file) ? QUrl{item.file}
                                                  : QUrl::fromLocalFile(item.file);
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
        {CollapsedRole, "collapsed"},
        {TitleRole, "title"},
        {SourceRole, "source"},
        {CountRole, "count"},
        {CheckedRole, "checked"},
        {LineRole, "line"},
        {BeforeRole, "before"},
        {AfterRole, "after"},
        {PositionRole, "position"},
        {ColumnRole, "column"},
        {FileRole, "file"},
        {FileUrlRole, "fileUrl"},
        {FixableRole, "fixable"},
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
    // The project's list stays while hidden, with what was chosen in it: shown again as it was.
    if (active && (!project() || (m_flags & ProjectStale) != 0U)) {
        reload();
        return;
    }
    if (!active) {
        ++m_request;
        setLoading(false);
        if (!project()) {
            setItems({});
        }
    }
}

qint32 Fixes::fixCount() const
{
    return static_cast<qint32>(std::ranges::count_if(m_items, &Item::fixable));
}

void Fixes::setLinters(lint::Linters *linters)
{
    if (linters == m_linters) {
        return;
    }
    if (m_linters != nullptr) {
        disconnect(m_linters, nullptr, this, nullptr);
    }
    m_linters = linters;
    if (m_linters != nullptr) {
        connect(m_linters, &lint::Linters::findingsChanged, this, [this] {
            if (active() && project()) {
                reload();
                return;
            }
            m_flags |= ProjectStale;
        });
    }
    emit lintersChanged();
}

void Fixes::setFolder(const QUrl &folder)
{
    if (folder == m_folder) {
        return;
    }
    m_folder = folder;
    const QString path{lint::Linters::fileKey(folder)};
    m_folderPath = path.isEmpty() ? QString{} : path + u'/';
    emit folderChanged();
    m_flags |= ProjectStale;
    if (active() && project()) {
        reload();
    }
}

void Fixes::setProject(bool project)
{
    if (project == this->project()) {
        return;
    }
    m_flags = (project ? (m_flags | Project) : (m_flags & ~Project)) | ProjectStale;
    m_leftOut = 0;
    emit projectChanged();
    if (active()) {
        reload();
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
    if (project()) {
        readProject();
        return;
    }
    if (m_document == nullptr) {
        setItems({});
        return;
    }
    // The server's, unless it sends them along; the linter's always come with its findings.
    const QList<TextDocument::Diagnostic> &diagnostics{m_document->textDocument()->serverDiagnostics()};
    const bool inlineFixes{std::ranges::any_of(diagnostics, [](const TextDocument::Diagnostic &diagnostic) {
        return !diagnostic.fixes.isEmpty();
    })};
    if (inlineFixes || diagnostics.isEmpty() || m_servers == nullptr) {
        setItems(inlineItems());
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

QList<Fixes::Item> Fixes::inlineItems() const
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
            .file = {},
            .changes = diagnostic.fixes.first().changes,
            .edits = {},
            .elsewhere = {},
            .position = diagnostic.start,
            .line = 0,
            .column = 0,
            .finding = -1,
        };
        describe(item);
        items.append(std::move(item));
    }
    return items;
}

void Fixes::readProject()
{
    m_flags &= ~ProjectStale;
    QList<Item> items;
    const QList<lint::Finding> &findings{m_linters != nullptr ? m_linters->findings() : QList<lint::Finding>{}};
    items.reserve(findings.size());
    for (qsizetype index{0}; index < findings.size(); ++index) {
        const lint::Finding &finding{findings.at(index)};
        if (m_folderPath.isEmpty() || !finding.file.startsWith(m_folderPath)) {
            continue;
        }
        items.append({
            .code = finding.code,
            .source = finding.source,
            .title = finding.message.section(u'\n', 0, 0),
            .before = finding.lineText,
            .after = finding.fix.isEmpty() ? finding.lineText : finding.fixedLine,
            .file = finding.file,
            .changes = {},
            .edits = finding.fix,
            .elsewhere = {},
            .position = finding.start,
            .line = finding.line,
            .column = finding.column,
            .finding = index,
        });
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
        const QJsonObject command{action[u"command"_s].toObject()};
        // A bare Command (no kind) or a refactoring is Quick Fix's.
        if ((!action[u"edit"_s].isObject() && command.isEmpty()) || (!fixAll && kind != u"quickfix"_s)) {
            continue;
        }
        QHash<QUrl, QJsonArray> files{editsByFile(action[u"edit"_s].toObject())};
        const QList<TextDocument::Change> changes{changesIn(buffer, files.take(uri))};
        QJsonObject elsewhere;
        for (auto file{files.cbegin()}; file != files.cend(); ++file) {
            elsewhere.insert(file.key().toString(), file.value());
        }
        if (changes.isEmpty() && elsewhere.isEmpty() && command.isEmpty()) {
            continue;
        }
        const QJsonValue diagnostic{action[u"diagnostics"_s][0]};
        Item item{
            .code = fixAll ? tr("Fix all auto-fixable problems") : diagnostic[u"code"_s].toVariant().toString(),
            .source = diagnostic[u"source"_s].toString(),
            .title = fixAll ? action[u"title"_s].toString() : plainMessage(diagnostic[u"message"_s].toString()),
            .before = {},
            .after = {},
            .file = {},
            .changes = changes,
            .edits = {},
            .elsewhere = elsewhere.isEmpty() ? QJsonObject{} : QJsonObject{{u"changes"_s, elsewhere}},
            .command = command,
            .position = changes.isEmpty() ? positionIn(buffer, diagnostic[u"range"_s][u"start"_s])
                                          : changes.first().range.position,
            .line = 0,
            .column = 0,
            .finding = -1,
        };
        describe(item);
        items.append(std::move(item));
    }
    // The linter's, beside the server's.
    items.append(inlineItems());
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
    std::ranges::stable_sort(items, [](const Item &one, const Item &other) {
        return std::tie(one.file, one.position) < std::tie(other.file, other.position);
    });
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
        m_checked.append(item.fixable() && !m_off.contains(name));
    }
    layOutRows();
    endResetModel();
    selectionMade();
    emit collapsedChanged();
}

void Fixes::layOutRows()
{
    m_rows.clear();
    for (qint32 group{0}; group < m_groups.size(); ++group) {
        m_rows.append({.group = group, .item = -1});
        if (!m_expanded.contains(m_groups.at(group).code)) {
            continue;
        }
        for (const qint32 item : std::as_const(m_groups.at(group).items)) {
            m_rows.append({.group = group, .item = item});
        }
    }
}

void Fixes::toggleCollapsed(qint32 row)
{
    if (row < 0 || row >= m_rows.size() || m_rows.at(row).item >= 0) {
        return;
    }
    const Group &group{m_groups.at(m_rows.at(row).group)};
    const auto count{static_cast<qint32>(group.items.size())};
    if (!m_expanded.contains(group.code)) {
        m_expanded.insert(group.code);
        beginInsertRows({}, row + 1, row + count);
        m_rows.insert(row + 1, count, {});
        std::ranges::transform(group.items, m_rows.begin() + row + 1, [at = m_rows.at(row).group](qint32 item) {
            return Row{.group = at, .item = item};
        });
        endInsertRows();
    } else {
        m_expanded.remove(group.code);
        beginRemoveRows({}, row + 1, row + count);
        m_rows.remove(row + 1, count);
        endRemoveRows();
    }
    emit dataChanged(index(row), index(row), {CollapsedRole});
    emit collapsedChanged();
}

void Fixes::setAllCollapsed(bool collapsed)
{
    beginResetModel();
    for (const Group &group : std::as_const(m_groups)) {
        if (collapsed) {
            m_expanded.remove(group.code);
        } else {
            m_expanded.insert(group.code);
        }
    }
    layOutRows();
    endResetModel();
    emit collapsedChanged();
}

bool Fixes::allCollapsed() const
{
    return std::ranges::none_of(m_groups, [this](const Group &group) { return m_expanded.contains(group.code); });
}

qint32 Fixes::allChecked() const
{
    const qint32 chosen{selectedCount()};
    if (chosen == 0) {
        return Qt::Unchecked;
    }
    return chosen == fixCount() ? Qt::Checked : Qt::PartiallyChecked;
}

void Fixes::setAllChecked(bool checked)
{
    for (qsizetype item{0}; item < m_items.size(); ++item) {
        m_checked[item] = checked && m_items.at(item).fixable();
    }
    for (const Group &group : std::as_const(m_groups)) {
        if (checked) {
            m_off.remove(group.code);
        } else {
            m_off.insert(group.code);
        }
    }
    if (!m_rows.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<qint32>(m_rows.size()) - 1), {CheckedRole});
    }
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
        if (!m_items.at(chosen.item).fixable()) {
            return;
        }
        m_checked[chosen.item] = !m_checked.at(chosen.item);
    } else {
        const bool all{std::ranges::all_of(group.items, [this](qint32 item) {
            return m_checked.at(item) || !m_items.at(item).fixable();
        })};
        for (const qint32 item : group.items) {
            m_checked[item] = !all && m_items.at(item).fixable();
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
    const auto shown{m_expanded.contains(group.code) ? static_cast<qint32>(group.items.size()) : 0};
    emit dataChanged(index(firstRow), index(firstRow + shown), {CheckedRole});
    selectionMade();
}

Fixes::Taken Fixes::taken() const
{
    Taken taken;
    // By file (the document's: ""), disjoint and sorted by start: so are their ends.
    QHash<QString, QList<std::pair<qsizetype, qsizetype>>> spans;
    QList<qint32> commands;
    for (qint32 index{0}; index < m_items.size(); ++index) {
        if (!m_checked.at(index)) {
            continue;
        }
        if (!m_items.at(index).command.isEmpty()) {
            commands.append(index);
            continue;
        }
        const QList<Span> mine{spansOf(m_items.at(index))};
        // Touching counts: two insertions at one place have no order.
        const bool overlaps{std::ranges::any_of(mine, [&spans](const Span &span) {
            const QList<std::pair<qsizetype, qsizetype>> &taken{spans[span.file]};
            const auto after{std::ranges::lower_bound(taken, span.start, {}, [](const auto &each) {
                return each.second;
            })};
            return after != taken.end() && after->first <= span.end;
        })};
        if (overlaps) {
            ++taken.left;
            continue;
        }
        taken.items.append(index);
        for (const Span &span : mine) {
            QList<std::pair<qsizetype, qsizetype>> &file{spans[span.file]};
            const std::pair<qsizetype, qsizetype> range{span.start, span.end};
            file.insert(std::ranges::lower_bound(file, range), range);
        }
    }
    // A command's arguments are for the text as it is: one alone, the rest at the next pass.
    if (taken.items.isEmpty() && !commands.isEmpty()) {
        taken.items.append(commands.takeFirst());
    }
    taken.left += commands.size();
    return taken;
}

void Fixes::setFormatters(format::Formatters *formatters)
{
    if (m_formatters == formatters) {
        return;
    }
    m_formatters = formatters;
    emit formattersChanged();
}

void Fixes::apply()
{
    if (project()) {
        applyProject();
        return;
    }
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
    const bool raw{std::ranges::any_of(chosen.items, [this](qint32 index) {
        return m_items.at(index).source == u"clang-tidy"_s;
    })};
    if (raw && !changes.isEmpty() && m_formatters != nullptr) {
        m_formatters->formatFixed(*m_document, text->linesOf(changes));
    }
    // A command alone (taken()): run once its edit is made; its own edit comes as workspace/applyEdit.
    const auto command{std::ranges::find_if(chosen.items, [this](qint32 index) {
        return !m_items.at(index).command.isEmpty();
    })};
    if (command != chosen.items.cend() && m_servers != nullptr) {
        m_servers->executeCommandFor(m_document, m_items.at(*command).command);
    }
    // The fixes made are stale until the server publishes again.
    ++m_request;
    setItems({});
    setLoading((!changes.isEmpty() || command != chosen.items.cend()) && active());
}

void Fixes::applyProject()
{
    if (m_linters == nullptr) {
        return;
    }
    const Taken chosen{taken()};
    QList<qsizetype> findings;
    findings.reserve(chosen.items.size());
    std::ranges::transform(chosen.items, std::back_inserter(findings), [this](qint32 index) {
        return m_items.at(index).finding;
    });
    // The analysis tells the list again (findingsChanged): the fixed ones gone.
    const lint::Linters::Applied applied{m_linters->apply(findings)};
    m_leftOut = static_cast<qint32>(applied.left);
    emit selectionChanged();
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
