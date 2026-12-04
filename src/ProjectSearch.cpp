#include "ProjectSearch.h"

#include "Document.h"
#include "FileSearch.h"
#include "FileTree.h"
#include "OpenDocuments.h"
#include "QmlLinks.h"
#include "TextCodec.h"
#include "editor/TextDocument.h"
#include "lint/LintOutput.h"
#include "lsp/LanguageServers.h"
#include "remote/Connection.h"
#include "remote/Files.h"
#include "remote/Host.h"
#include "remote/Hosts.h"
#include "remote/Ssh.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QPromise>
#include <QSaveFile>
#include <QThreadPool>

#include <algorithm>
#include <ranges>
#include <utility>

namespace kode
{

using namespace Qt::StringLiterals;

namespace
{

constexpr qsizetype mostFiles{200000};
// Larger files are logs and data, not what one searches.
constexpr qint64 largestFile{8LL * 1024 * 1024};
// As git tells a binary file.
constexpr qint64 headBytes{8000};
// A line is shown from a little before its match: the sidebar is narrow.
constexpr qsizetype previewLength{200};
constexpr qsizetype previewLead{40};
// Results go to the GUI thread this often, at the latest.
constexpr qint64 batchMs{100};
// Rows of files: their internal id; a match's is its file's row + 1.
constexpr quintptr fileId{0};
// QML uses asked of qmlls at most.
constexpr qsizetype mostConfirmed{2000};
// A host search's steps under way.
constexpr quint32 hostListing{1U << 0U};
constexpr quint32 hostStating{1U << 1U};

struct Query {
    QHash<QString, QString> texts;
    QStringList includes;
    QStringList excludes;
    QRegularExpression expression;
    QString folder;
};

QStringList patternsOf(const QString &list)
{
    QStringList patterns{list.split(u',', Qt::SkipEmptyParts)};
    for (QString &pattern : patterns) {
        pattern = pattern.trimmed();
    }
    patterns.removeAll(QString{});
    return patterns;
}

bool matchesAny(const QStringList &patterns, const QString &relative)
{
    const QString name{relative.section(u'/', -1)};
    return std::ranges::any_of(patterns, [&](const QString &pattern) {
        return QDir::match(pattern, name) || QDir::match(pattern, relative);
    });
}

// A file's text as the editor would show it; nothing for a binary or too large one.
std::optional<QString> readText(const QString &path)
{
    QFile file{path};
    if (file.size() > largestFile || !file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    if (codec::isBinary(file.peek(headBytes))) {
        return std::nullopt;
    }
    return lint::sourceText(file.readAll()).text;
}

ProjectSearch::Match matchIn(const QString &line, qsizetype lineNumber, qsizetype column, qsizetype length)
{
    // Leading indentation aside; from a little before the match, "…" for what is left out.
    qsizetype start{0};
    while (start < column && start < line.size() && line.at(start).isSpace()) {
        ++start;
    }
    const bool cut{column - start > previewLead};
    start = cut ? column - previewLead : start;
    const QString ellipsis{cut ? u"…"_s : QString{}};
    return {
        .preview = ellipsis + line.mid(start, previewLength),
        .line = lineNumber,
        .column = column,
        .length = length,
        .previewColumn = column - start + ellipsis.size(),
    };
}

// `text`'s matches, line by line; at most `room`.
QList<ProjectSearch::Match> matchesIn(const QString &text, const QRegularExpression &expression, qsizetype room)
{
    QList<ProjectSearch::Match> matches;
    qsizetype lineNumber{0};
    for (qsizetype start{0}; start <= text.size() && matches.size() < room; ++lineNumber) {
        qsizetype end{text.indexOf(u'\n', start)};
        end = end < 0 ? text.size() : end;
        const QString line{text.sliced(start, end - start)};
        QRegularExpressionMatchIterator found{expression.globalMatch(line)};
        while (found.hasNext() && matches.size() < room) {
            const QRegularExpressionMatch match{found.next()};
            if (match.capturedLength() > 0) {
                matches.append(matchIn(line, lineNumber, match.capturedStart(), match.capturedLength()));
            }
        }
        start = end + 1;
    }
    return matches;
}

void searchFolder(QPromise<QList<ProjectSearch::FileResult>> &promise, const Query &query)
{
    promise.start();
    QList<ProjectSearch::FileResult> batch;
    QDeadlineTimer due{batchMs};
    qsizetype room{ProjectSearch::mostMatches};
    for (const QString &relative : FileSearch::listFiles(query.folder, false, mostFiles)) {
        if (promise.isCanceled() || room == 0) {
            break;
        }
        if ((!query.includes.isEmpty() && !matchesAny(query.includes, relative)) ||
            matchesAny(query.excludes, relative)) {
            continue;
        }
        const QString path{query.folder + u'/' + relative};
        const auto open{query.texts.constFind(path)};
        const std::optional<QString> text{open != query.texts.cend() ? std::optional{*open} : readText(path)};
        if (!text) {
            continue;
        }
        QList<ProjectSearch::Match> matches{matchesIn(*text, query.expression, room)};
        if (!matches.isEmpty()) {
            room -= matches.size();
            batch.append({.path = path, .matches = std::move(matches), .hash = qHash(text->toUtf8())});
        }
        if (!batch.isEmpty() && due.hasExpired()) {
            promise.addResult(std::exchange(batch, {}));
            due.setRemainingTime(batchMs);
        }
    }
    if (!batch.isEmpty()) {
        promise.addResult(std::move(batch));
    }
    promise.finish();
}

// The text a place is in: its open document's, else its file's.
bool isHeader(const QString &name)
{
    static const QStringList headers{u"*.h"_s, u"*.hh"_s, u"*.hpp"_s, u"*.hxx"_s};
    return std::ranges::any_of(headers, [&name](const QString &pattern) { return QDir::match(pattern, name); });
}

QString textAt(const OpenDocuments *documents, const QUrl &file)
{
    Document *const document{documents != nullptr ? documents->find(file) : nullptr};
    if (document != nullptr && !document->loading()) {
        return document->textDocument()->text();
    }
    return file.isLocalFile() ? readText(file.toLocalFile()).value_or(QString{}) : QString{};
}

QString lineOf(const QString &text, qsizetype line)
{
    qsizetype start{0};
    for (qsizetype at{0}; at < line && start >= 0; ++at) {
        start = text.indexOf(u'\n', start);
        start = start < 0 ? -1 : start + 1;
    }
    if (start < 0) {
        return {};
    }
    const qsizetype end{text.indexOf(u'\n', start)};
    return text.sliced(start, (end < 0 ? text.size() : end) - start);
}

// Where each line of `text` starts.
QList<qsizetype> lineStarts(const QString &text)
{
    QList<qsizetype> starts{0};
    for (qsizetype at{text.indexOf(u'\n')}; at >= 0; at = text.indexOf(u'\n', at + 1)) {
        starts.append(at + 1);
    }
    return starts;
}

// What `replacement` turns the match at `start` of `line` into: $0…$9 are its captures.
QString
replacementFor(const QString &line, qsizetype start, const QRegularExpression &expression, const QString &replacement);

// `matches` of `text` replaced: one change each.
QList<TextDocument::Change> changesFor(
    const QString &text,
    const QList<ProjectSearch::Match> &matches,
    const QRegularExpression &expression,
    const QString &replacement
)
{
    const QList<qsizetype> starts{lineStarts(text)};
    QList<TextDocument::Change> changes;
    changes.reserve(matches.size());
    for (const ProjectSearch::Match &match : matches) {
        const qsizetype start{starts.at(match.line)};
        const qsizetype end{match.line + 1 < starts.size() ? starts.at(match.line + 1) - 1 : text.size()};
        const QString line{text.sliced(start, end - start)};
        changes.append({
            .range = {.position = start + match.column, .count = match.length},
            .text = replacementFor(line, match.column, expression, replacement),
        });
    }
    return changes;
}

QString applied(QString text, const QList<TextDocument::Change> &changes)
{
    for (const TextDocument::Change &change : std::views::reverse(changes)) {
        text.replace(change.range.position, change.range.count, change.text);
    }
    return text;
}

QString
replacementFor(const QString &line, qsizetype start, const QRegularExpression &expression, const QString &replacement)
{
    if (!replacement.contains(u'$')) {
        return replacement;
    }
    const QRegularExpressionMatch captured{
        expression.match(line, start, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption)
    };
    QString result;
    for (qsizetype i{0}; i < replacement.size(); ++i) {
        const QChar character{replacement.at(i)};
        if (character != u'$' || i + 1 == replacement.size() || !replacement.at(i + 1).isDigit()) {
            result.append(character);
            continue;
        }
        result.append(captured.captured(replacement.at(i + 1).digitValue()));
        ++i;
    }
    return result;
}

} // namespace

struct ProjectSearch::HostSearch {
    QRegularExpression expression;
    QPointer<remote::Connection> connection;
    QStringList toStat;
    QStringList toRead;
    qsizetype room{ProjectSearch::mostMatches};
    qint32 reading{0};
    quint32 flags{hostListing};
};

ProjectSearch::ProjectSearch(QObject *parent) : QAbstractItemModel(parent)
{
    connect(&m_watcher, &QFutureWatcher<QList<FileResult>>::resultsReadyAt, this, &ProjectSearch::received);
    connect(&m_watcher, &QFutureWatcher<QList<FileResult>>::finished, this, &ProjectSearch::finished);
}

ProjectSearch::~ProjectSearch()
{
    m_watcher.cancel();
    m_watcher.waitForFinished();
}

QModelIndex ProjectSearch::index(qint32 row, qint32 column, const QModelIndex &parent) const
{
    if (column != 0 || row < 0) {
        return {};
    }
    if (!parent.isValid()) {
        return row < m_results.size() ? createIndex(row, 0, fileId) : QModelIndex{};
    }
    if (parent.internalId() != fileId || row >= m_results.at(parent.row()).matches.size()) {
        return {};
    }
    return createIndex(row, 0, static_cast<quintptr>(parent.row()) + 1);
}

QModelIndex ProjectSearch::parent(const QModelIndex &child) const
{
    if (!child.isValid() || child.internalId() == fileId) {
        return {};
    }
    return createIndex(static_cast<qint32>(child.internalId() - 1), 0, fileId);
}

qint32 ProjectSearch::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid()) {
        return static_cast<qint32>(m_results.size());
    }
    return parent.internalId() == fileId ? static_cast<qint32>(m_results.at(parent.row()).matches.size()) : 0;
}

qint32 ProjectSearch::columnCount(const QModelIndex & /*parent*/) const
{
    return 1;
}

QVariant ProjectSearch::data(const QModelIndex &index, qint32 role) const
{
    if (!index.isValid()) {
        return {};
    }
    const bool isFile{index.internalId() == fileId};
    const FileResult &file{m_results.at(isFile ? index.row() : static_cast<qint32>(index.internalId() - 1))};
    const Match *const match{isFile ? nullptr : &file.matches.at(index.row())};
    switch (role) {
    case IsFileRole:
        return isFile;
    case FileNameRole:
        return QFileInfo{file.path}.fileName();
    case MarkedTextRole:
        return match != nullptr ? marked(*match) : QString{};
    case PathRole:
        return relativeFolder(file.path);
    case FileUrlRole:
        return urlOf(file.path);
    case LineRole:
        return match != nullptr ? match->line : qsizetype{-1};
    case ColumnRole:
        return match != nullptr ? match->column : qsizetype{0};
    case CountRole:
        return static_cast<qint32>(file.matches.size());
    case IconSourceRole:
        return FileTree::iconSource(file.path, false);

    default:
        return {};
    }
}

QHash<qint32, QByteArray> ProjectSearch::roleNames() const
{
    return {
        {IsFileRole, "isFile"},
        {FileNameRole, "fileName"},
        {MarkedTextRole, "markedText"},
        {PathRole, "path"},
        {FileUrlRole, "fileUrl"},
        {LineRole, "line"},
        {ColumnRole, "column"},
        {CountRole, "count"},
        {IconSourceRole, "iconSource"},

    };
}

void ProjectSearch::setFolder(const QUrl &folder)
{
    if (folder == m_folder) {
        return;
    }
    m_folder = folder;
    emit folderChanged();
    clear();
}

void ProjectSearch::setPattern(const QString &pattern)
{
    if (pattern == m_pattern) {
        return;
    }
    m_pattern = pattern;
    emit queryChanged();
}

void ProjectSearch::setFlag(quint64 flag, bool on)
{
    if (((m_flags & flag) != 0U) == on) {
        return;
    }
    m_flags = on ? (m_flags | flag) : (m_flags & ~flag);
    emit queryChanged();
}

void ProjectSearch::setCaseSensitive(bool on)
{
    setFlag(CaseSensitive, on);
}

void ProjectSearch::setWholeWords(bool on)
{
    setFlag(WholeWords, on);
}

void ProjectSearch::setRegularExpression(bool on)
{
    setFlag(RegularExpression, on);
}

void ProjectSearch::setIncludes(const QString &includes)
{
    if (includes == m_includes) {
        return;
    }
    m_includes = includes;
    emit queryChanged();
}

void ProjectSearch::setExcludes(const QString &excludes)
{
    if (excludes == m_excludes) {
        return;
    }
    m_excludes = excludes;
    emit queryChanged();
}

void ProjectSearch::setMarkColor(const QColor &color)
{
    if (color == m_markColor) {
        return;
    }
    m_markColor = color;
    emit markColorChanged();
}

QRegularExpression ProjectSearch::expression() const
{
    if (m_pattern.isEmpty()) {
        return QRegularExpression{u"("_s};
    }
    QString source{regularExpression() ? m_pattern : QRegularExpression::escape(m_pattern)};
    if (wholeWords()) {
        source = u"(?<!\\w)(?:"_s + source + u")(?!\\w)"_s;
    }
    QRegularExpression::PatternOptions options{QRegularExpression::UseUnicodePropertiesOption};
    if (!caseSensitive()) {
        options |= QRegularExpression::CaseInsensitiveOption;
    }
    QRegularExpression made{source, options};
    made.optimize();
    return made;
}

QString ProjectSearch::error() const
{
    if (m_pattern.isEmpty()) {
        return {};
    }
    const QRegularExpression made{expression()};
    return made.isValid() ? QString{} : made.errorString();
}

void ProjectSearch::search()
{
    cancel();
    reset({});
    m_searched = expression();
    if (m_pattern.isEmpty() || !m_searched.isValid()) {
        return;
    }
    start(m_searched, patternsOf(m_includes), patternsOf(m_excludes));
}

void ProjectSearch::start(
    const QRegularExpression &expression,
    const QStringList &includes,
    const QStringList &excludes
)
{
    if (onHost()) {
        startOnHost(expression, includes, excludes);
        return;
    }
    if (!m_folder.isLocalFile()) {
        setSearching(false);
        return;
    }
    Query query{
        .texts = m_documents != nullptr ? m_documents->textsUnder(m_folder.toLocalFile()) : QHash<QString, QString>{},
        .includes = includes,
        .excludes = excludes,
        .expression = expression,
        .folder = QDir::cleanPath(m_folder.toLocalFile()),
    };
    QPromise<QList<FileResult>> promise;
    m_watcher.setFuture(promise.future());
    setSearching(true);
    QThreadPool::globalInstance()->start([promise = std::move(promise), query = std::move(query)]() mutable {
        searchFolder(promise, query);
    });
}

void ProjectSearch::cancel()
{
    ++m_hostRun;
    m_host.reset();
    m_flags &= ~Steps;
    m_askTicket = 0;
    m_candidates.clear();
    m_watcher.cancel();
    // A new future: the cancelled one's results no longer arrive.
    m_watcher.setFuture(QFuture<QList<FileResult>>{});
    setSearching(false);
}

void ProjectSearch::clear()
{
    cancel();
    reset({});
}

void ProjectSearch::reset(const QString &title)
{
    beginResetModel();
    m_results.clear();
    m_matchCount = 0;
    m_title = title;
    m_flags &= ~Capped;
    endResetModel();
    emit resultsChanged();
}

void ProjectSearch::received(qint32 first, qint32 end)
{
    for (qint32 at{first}; at < end; ++at) {
        if ((m_flags & Gathering) != 0U) {
            m_candidates.append(m_watcher.resultAt(at));
        } else {
            append(m_watcher.resultAt(at));
        }
    }
}

void ProjectSearch::append(QList<FileResult> results)
{
    QList<FileResult> added;
    for (FileResult &result : results) {
        const auto known{std::ranges::find_if(m_results, [&result](const FileResult &each) {
            return each.path == result.path;
        })};
        if (known == m_results.end()) {
            added.append(std::move(result));
            continue;
        }
        // A file already listed (a reference the server found): its other matches after its own.
        result.matches.removeIf([&known](const Match &match) {
            return std::ranges::any_of(known->matches, [&match](const Match &each) {
                return each.line == match.line && each.column == match.column;
            });
        });
        if (result.matches.isEmpty()) {
            continue;
        }
        const auto row{static_cast<qint32>(known - m_results.begin())};
        const auto from{static_cast<qint32>(known->matches.size())};
        beginInsertRows(index(row, 0), from, from + static_cast<qint32>(result.matches.size()) - 1);
        m_matchCount += result.matches.size();
        known->matches.append(std::move(result.matches));
        endInsertRows();
        emit dataChanged(index(row, 0), index(row, 0), {CountRole});
    }
    if (added.isEmpty()) {
        emit resultsChanged();
        return;
    }
    const auto first{static_cast<qint32>(m_results.size())};
    beginInsertRows({}, first, first + static_cast<qint32>(added.size()) - 1);
    for (FileResult &result : added) {
        m_matchCount += result.matches.size();
        m_results.append(std::move(result));
    }
    endInsertRows();
    if (m_matchCount >= mostMatches) {
        m_flags |= Capped;
    }
    emit resultsChanged();
}

void ProjectSearch::finished()
{
    if ((m_flags & Gathering) != 0U) {
        m_flags &= ~Gathering;
        confirmQmlUses();
        return;
    }
    if ((m_flags & Steps) == 0U) {
        setSearching(false);
    }
}

void ProjectSearch::setDocuments(OpenDocuments *documents)
{
    if (documents == m_documents) {
        return;
    }
    if (m_documents != nullptr) {
        disconnect(m_documents->languageServers(), nullptr, this, nullptr);
    }
    m_documents = documents;
    if (m_documents != nullptr) {
        connect(m_documents->languageServers(), &lsp::LanguageServers::placesAnswered, this, &ProjectSearch::answered);
    }
    emit documentsChanged();
}

void ProjectSearch::stopSteps()
{
    m_flags &= ~Steps;
    m_askTicket = 0;
    m_candidates.clear();
    m_targets.clear();
    setSearching(false);
}

void ProjectSearch::setSearching(bool on)
{
    if (on == searching()) {
        return;
    }
    m_flags = on ? (m_flags | Searching) : (m_flags & ~Searching);
    emit searchingChanged();
}

void ProjectSearch::dismiss(const QModelIndex &index)
{
    if (!index.isValid() || index.model() != this) {
        return;
    }
    // A file's last match goes with its file.
    const bool wholeFile{index.internalId() == fileId || m_results.at(parent(index).row()).matches.size() == 1};
    if (wholeFile) {
        const qint32 row{index.internalId() == fileId ? index.row() : parent(index).row()};
        beginRemoveRows({}, row, row);
        m_matchCount -= m_results.at(row).matches.size();
        m_results.removeAt(row);
        endRemoveRows();
        emit resultsChanged();
        return;
    }
    const QModelIndex file{parent(index)};
    beginRemoveRows(file, index.row(), index.row());
    m_results[file.row()].matches.removeAt(index.row());
    --m_matchCount;
    endRemoveRows();
    emit dataChanged(file, file, {CountRole});
    emit resultsChanged();
}

QStringList ProjectSearch::replaceAll(const QString &replacement)
{
    if (!replaceable() || searching()) {
        return {};
    }
    // The matches listed, as searched (options changed since aside): nothing is searched again.
    const QRegularExpression made{m_searched};
    QStringList failed;
    qint32 count{0};
    qint32 files{0};
    for (const FileResult &result : std::as_const(m_results)) {
        if (!replaceIn(result, made, replacement)) {
            failed.append(result.path);
            continue;
        }
        count += static_cast<qint32>(result.matches.size());
        ++files;
    }
    reset({});
    emit replaced(count, files);
    return failed;
}

bool ProjectSearch::replaceIn(
    const FileResult &result,
    const QRegularExpression &expression,
    const QString &replacement
)
{
    Document *const document{m_documents != nullptr ? m_documents->find(urlOf(result.path)) : nullptr};
    const bool open{document != nullptr && !document->loading()};
    if (!open && onHost()) {
        return replaceOnHost(result, expression, replacement);
    }
    lint::SourceText source;
    if (open) {
        source.text = document->textDocument()->text();
    } else {
        QFile file{result.path};
        if (!file.open(QIODevice::ReadOnly)) {
            return false;
        }
        source = lint::sourceText(file.readAll());
    }
    if (qHash(source.text.toUtf8()) != result.hash) {
        return false;
    }
    const QList<TextDocument::Change> changes{changesFor(source.text, result.matches, expression, replacement)};
    if (open) {
        TextDocument *const text{document->textDocument()};
        text->replaceEach(changes, text->place().caret);
        return true;
    }
    const std::optional<QByteArray> bytes{lint::sourceBytes(applied(source.text, changes), source)};
    QSaveFile saved{result.path};
    return bytes && saved.open(QIODevice::WriteOnly) && saved.write(*bytes) == bytes->size() && saved.commit();
}

void ProjectSearch::awaitLocations(const QString &title)
{
    cancel();
    reset(title);
    setSearching(true);
}

bool ProjectSearch::generated(const QString &path) const
{
    const QString folder{folderPath()};
    if (folder.isEmpty() || !path.startsWith(folder + u'/')) {
        return false;
    }
    const QStringList parts{path.sliced(folder.size() + 1).split(u'/')};
    return std::ranges::any_of(parts.first(parts.size() - 1), &FileSearch::leftOut);
}

void ProjectSearch::showLocations(const QString &title, const QVariantList &locations)
{
    cancel();
    reset(title);
    addLocations(locations);
}

void ProjectSearch::addLocations(const QVariantList &locations)
{
    QList<FileResult> results;
    QHash<QString, qsizetype> byPath;
    QHash<QString, QString> texts;
    for (const QVariant &item : locations) {
        const QVariantMap location{item.toMap()};
        const QUrl file{location.value(u"file"_s).toUrl()};
        if (!file.isLocalFile()) {
            continue;
        }
        const QString path{file.toLocalFile()};
        if (generated(path)) {
            continue;
        }
        if (!texts.contains(path)) {
            texts.insert(path, textAt(m_documents, file));
            byPath.insert(path, results.size());
            results.append({.path = path, .matches = {}, .hash = 0});
        }
        const qsizetype line{location.value(u"line"_s).toLongLong()};
        const qsizetype column{location.value(u"column"_s).toLongLong()};
        const qsizetype length{std::max(location.value(u"length"_s).toLongLong(), qint64{1})};
        results[byPath.value(path)].matches.append(matchIn(lineOf(texts.value(path), line), line, column, length));
    }
    for (FileResult &result : results) {
        const auto place{[](const Match &match) { return std::pair{match.line, match.column}; }};
        std::ranges::sort(result.matches, {}, place);
        const auto repeated{std::ranges::unique(result.matches, {}, place)};
        result.matches.erase(repeated.begin(), repeated.end());
    }
    append(std::move(results));
}

void ProjectSearch::showReferences(
    const QString &title,
    const QString &word,
    const QUrl &file,
    qint32 line,
    qint32 column,
    const QVariantList &locations
)
{
    showLocations(title, locations);
    if (m_documents == nullptr || !file.isLocalFile()) {
        return;
    }
    if (file.fileName().endsWith(u".qml"_s)) {
        m_word = word;
        m_askTicket = m_documents->languageServers()->requestAt(
            u"QML"_s,
            u"textDocument/definition"_s,
            {{.file = file, .line = line, .column = column}}
        );
        if (m_askTicket != 0) {
            m_flags |= AskingDefinition;
            setSearching(true);
        }
        return;
    }
    gatherQmlUses(word, locations);
}

void ProjectSearch::gatherQmlUses(const QString &word, const QVariantList &locations)
{
    QStringList names;
    m_targets.clear();
    for (const QVariant &item : locations) {
        const QVariantMap location{item.toMap()};
        const QUrl place{location.value(u"file"_s).toUrl()};
        if (!place.isLocalFile() || !isHeader(place.fileName())) {
            continue;
        }
        const qml::Exposed exposed{
            qml::exposedAt(textAt(m_documents, place), location.value(u"line"_s).toLongLong(), word)
        };
        for (const QString &name : exposed.names) {
            if (const QString escaped{QRegularExpression::escape(name)}; !names.contains(escaped)) {
                names.append(escaped);
            }
        }
        for (const qsizetype line : exposed.lines) {
            m_targets[QDir::cleanPath(place.toLocalFile())].insert(line);
        }
    }
    if (names.isEmpty()) {
        stopSteps();
        return;
    }
    m_flags |= Gathering;
    start(QRegularExpression{u"(?<!\\w)(?:%1)(?!\\w)"_s.arg(names.join(u'|'))}, {u"*.qml"_s}, {});
}

void ProjectSearch::confirmQmlUses()
{
    QList<lsp::LanguageServers::Place> places;
    for (const FileResult &result : std::as_const(m_candidates)) {
        for (const Match &match : result.matches) {
            places.append({.file = QUrl::fromLocalFile(result.path), .line = match.line, .column = match.column});
        }
    }
    places.resize(std::min(places.size(), mostConfirmed));
    m_askTicket = places.isEmpty() || m_documents == nullptr
                      ? 0
                      : m_documents->languageServers()->requestAt(u"QML"_s, u"textDocument/definition"_s, places);
    if (m_askTicket == 0) {
        stopSteps();
        return;
    }
    m_flags |= Confirming;
    setSearching(true);
}

void ProjectSearch::answered(qint32 ticket, const QList<QVariantList> &answers)
{
    if (ticket != m_askTicket || answers.isEmpty()) {
        return;
    }
    m_askTicket = 0;
    if ((m_flags & AskingDefinition) != 0U) {
        m_flags &= ~AskingDefinition;
        definitionFound(answers.first());
        return;
    }
    if ((m_flags & AskingCppReferences) != 0U) {
        m_flags &= ~AskingCppReferences;
        addLocations(answers.first());
        gatherQmlUses(m_word, answers.first());
        return;
    }
    if ((m_flags & Confirming) != 0U) {
        m_flags &= ~Confirming;
        confirmed(answers);
    }
}

void ProjectSearch::definitionFound(const QVariantList &found)
{
    const auto header{std::ranges::find_if(found, [](const QVariant &item) {
        const QUrl file{item.toMap().value(u"file"_s).toUrl()};
        return file.isLocalFile() && isHeader(file.fileName());
    })};
    if (header == found.end()) {
        stopSteps();
        return;
    }
    const QVariantMap location{header->toMap()};
    const QUrl file{location.value(u"file"_s).toUrl()};
    const std::optional<qml::Anchor> anchor{
        qml::cppAnchor(textAt(m_documents, file), location.value(u"line"_s).toLongLong(), m_word)
    };
    if (!anchor.has_value()) {
        stopSteps();
        return;
    }
    m_word = anchor->name;
    m_askTicket = m_documents->languageServers()->requestAt(
        u"C++"_s,
        u"textDocument/references"_s,
        {{.file = file, .line = anchor->line, .column = anchor->column}},
        QJsonObject{{u"context"_s, QJsonObject{{u"includeDeclaration"_s, true}}}}
    );
    if (m_askTicket == 0) {
        stopSteps();
        return;
    }
    m_flags |= AskingCppReferences;
}

void ProjectSearch::confirmed(const QList<QVariantList> &answers)
{
    // The same order as the places asked.
    qsizetype at{0};
    QList<FileResult> kept;
    for (const FileResult &result : std::as_const(m_candidates)) {
        FileResult confirmed{.path = result.path, .matches = {}, .hash = result.hash};
        for (const Match &match : result.matches) {
            // Parentheses: braces would make a list holding the list.
            const QVariantList found(at < answers.size() ? answers.at(at) : QVariantList{});
            ++at;
            const bool member{std::ranges::any_of(found, [this](const QVariant &item) {
                const QVariantMap location{item.toMap()};
                const QString path{QDir::cleanPath(location.value(u"file"_s).toUrl().toLocalFile())};
                return m_targets.value(path).contains(location.value(u"line"_s).toLongLong());
            })};
            if (member) {
                confirmed.matches.append(match);
            }
        }
        if (!confirmed.matches.isEmpty()) {
            kept.append(std::move(confirmed));
        }
    }
    append(std::move(kept));
    stopSteps();
}

QString ProjectSearch::relativeFolder(const QString &path) const
{
    const QString folder{folderPath()};
    const QString parent{QFileInfo{path}.path()};
    if (!folder.isEmpty() && (parent == folder || parent.startsWith(folder + u'/'))) {
        return parent.mid(folder.size() + 1);
    }
    const QString home{QDir::homePath()};
    return !onHost() && parent.startsWith(home) ? u"~"_s + parent.mid(home.size()) : parent;
}

QString ProjectSearch::marked(const Match &match) const
{
    const QString &text{match.preview};
    const qsizetype start{std::min(match.previewColumn, text.size())};
    const qsizetype end{std::min(start + match.length, text.size())};
    return text.first(start).toHtmlEscaped() +
           u"<span style=\"background-color:%1\">"_s.arg(m_markColor.name(QColor::HexArgb)) +
           text.sliced(start, end - start).toHtmlEscaped() + u"</span>"_s + text.sliced(end).toHtmlEscaped();
}

// --- On a host ---------------------------------------------------------------

namespace
{

// Paths stat-ed in one request; files read at once.
constexpr qsizetype statBatch{256};
constexpr qint32 mostReading{8};

remote::Connection *connectionOf(const QUrl &folder)
{
    const remote::Host *const host{remote::Hosts::shared().host(remote::ssh::destinationOf(folder))};
    return host != nullptr ? host->connection() : nullptr;
}

bool isFile(const remote::files::Entry &entry)
{
    return entry.type == "file"_L1 || (entry.type == "link"_L1 && entry.targetType == "file"_L1);
}

} // namespace

bool ProjectSearch::onHost() const
{
    return m_folder.scheme() == "ssh"_L1;
}

QString ProjectSearch::folderPath() const
{
    return QDir::cleanPath(onHost() ? m_folder.path() : m_folder.toLocalFile());
}

QUrl ProjectSearch::urlOf(const QString &path) const
{
    return onHost() ? remote::ssh::fileUrl(remote::ssh::destinationOf(m_folder), path) : QUrl::fromLocalFile(path);
}

void ProjectSearch::startOnHost(
    const QRegularExpression &expression,
    const QStringList &includes,
    const QStringList &excludes
)
{
    remote::Connection *const connection{connectionOf(m_folder)};
    if (connection == nullptr) {
        setSearching(false);
        return;
    }
    m_host = std::make_unique<HostSearch>();
    m_host->expression = expression;
    m_host->connection = connection;
    const quint64 run{++m_hostRun};
    setSearching(true);
    const QPointer<ProjectSearch> self{this};
    const QPointer<remote::Connection> link{connection};
    connection->request(
        u"search/files"_s,
        {{u"path"_s, folderPath()}, {u"showHidden"_s, false}},
        [self, link, run, includes, excludes](const remote::Connection::Result &result) {
            const auto channel{result ? static_cast<quint32>(result->toObject().value(u"channel"_s).toInteger()) : 0U};
            if (self == nullptr) {
                return;
            }
            if (link == nullptr || channel == 0U) {
                self->hostListed(run, {}, includes, excludes);
                return;
            }
            // Taken now: the paths follow the answer at once.
            link->receive(
                channel,
                [self, run, includes, excludes, bytes = QByteArray{}](
                    QByteArrayView piece,
                    remote::ChannelEnd end
                ) mutable {
                    if (end == remote::ChannelEnd::More) {
                        bytes.append(piece);
                        return;
                    }
                    if (self != nullptr) {
                        self->hostListed(
                            run,
                            QString::fromUtf8(bytes).split(u'\n', Qt::SkipEmptyParts),
                            includes,
                            excludes
                        );
                    }
                }
            );
        }
    );
}

void ProjectSearch::hostListed(
    quint64 run,
    const QStringList &relatives,
    const QStringList &includes,
    const QStringList &excludes
)
{
    if (m_host == nullptr || run != m_hostRun) {
        return;
    }
    const QString root{folderPath()};
    for (const QString &relative : relatives) {
        if (m_host->toStat.size() == mostFiles) {
            break;
        }
        if ((includes.isEmpty() || matchesAny(includes, relative)) && !matchesAny(excludes, relative)) {
            m_host->toStat.append(root + u'/' + relative);
        }
    }
    m_host->flags &= ~hostListing;
    statOnHost(run);
}

void ProjectSearch::statOnHost(quint64 run)
{
    if (m_host == nullptr || run != m_hostRun) {
        return;
    }
    HostSearch &host{*m_host};
    if ((host.flags & hostStating) != 0U || host.toStat.isEmpty() || host.room == 0 || host.connection == nullptr) {
        hostStepDone(run);
        return;
    }
    const QStringList batch{host.toStat.first(std::min(statBatch, host.toStat.size()))};
    host.toStat.remove(0, batch.size());
    host.flags |= hostStating;
    const QPointer<ProjectSearch> self{this};
    remote::files::stat(*host.connection, batch, [self, run, batch](const auto &entries) {
        if (self == nullptr || self->m_host == nullptr || run != self->m_hostRun) {
            return;
        }
        HostSearch &found{*self->m_host};
        found.flags &= ~hostStating;
        const QList<remote::files::Entry> each{entries.value_or(QList<remote::files::Entry>{})};
        for (qsizetype at{0}; at < each.size() && at < batch.size(); ++at) {
            // Larger files are logs and data, as here.
            if (isFile(each.at(at)) && each.at(at).version.size <= largestFile) {
                found.toRead.append(batch.at(at));
            }
        }
        self->readOnHost(run);
        self->statOnHost(run);
    });
}

void ProjectSearch::readOnHost(quint64 run)
{
    if (m_host == nullptr || run != m_hostRun) {
        return;
    }
    HostSearch &host{*m_host};
    while (host.reading < mostReading && !host.toRead.isEmpty() && host.room > 0 && host.connection != nullptr) {
        const QString path{host.toRead.takeFirst()};
        // An open document's text as it is, unsaved edits included.
        Document *const document{m_documents != nullptr ? m_documents->find(urlOf(path)) : nullptr};
        if (document != nullptr && !document->loading()) {
            searchHostText(path, document->textDocument()->text());
            continue;
        }
        ++host.reading;
        const QPointer<ProjectSearch> self{this};
        remote::files::read(*host.connection, path, [self, run, path](const auto &read) {
            if (self == nullptr || self->m_host == nullptr || run != self->m_hostRun) {
                return;
            }
            --self->m_host->reading;
            if (read && !codec::isBinary(read->bytes.first(std::min(headBytes, read->bytes.size())))) {
                self->searchHostText(path, lint::sourceText(read->bytes).text);
            }
            self->readOnHost(run);
        });
    }
    hostStepDone(run);
}

void ProjectSearch::searchHostText(const QString &path, const QString &text)
{
    QList<Match> matches{matchesIn(text, m_host->expression, m_host->room)};
    if (matches.isEmpty()) {
        return;
    }
    m_host->room -= matches.size();
    append({{.path = path, .matches = std::move(matches), .hash = qHash(text.toUtf8())}});
}

void ProjectSearch::hostStepDone(quint64 run)
{
    if (m_host == nullptr || run != m_hostRun) {
        return;
    }
    const HostSearch &host{*m_host};
    const bool more{host.room > 0 && host.connection != nullptr};
    const bool listing{(host.flags & (hostListing | hostStating)) != 0U || (more && !host.toStat.isEmpty())};
    if (host.reading > 0 || listing || (more && !host.toRead.isEmpty())) {
        return;
    }
    m_host.reset();
    setSearching(false);
}

bool ProjectSearch::replaceOnHost(
    const FileResult &result,
    const QRegularExpression &expression,
    const QString &replacement
)
{
    remote::Connection *const connection{connectionOf(m_folder)};
    if (connection == nullptr) {
        return false;
    }
    const QPointer<ProjectSearch> self{this};
    const QPointer<remote::Connection> link{connection};
    remote::files::read(*connection, result.path, [self, link, result, expression, replacement](const auto &read) {
        if (self == nullptr) {
            return;
        }
        const lint::SourceText source{read ? lint::sourceText(read->bytes) : lint::SourceText{}};
        // Only a file still as it was searched.
        if (link == nullptr || !read || qHash(source.text.toUtf8()) != result.hash) {
            emit self->notReplaced({result.path});
            return;
        }
        const std::optional<QByteArray> bytes{lint::sourceBytes(
            applied(source.text, changesFor(source.text, result.matches, expression, replacement)),
            source
        )};
        if (!bytes) {
            emit self->notReplaced({result.path});
            return;
        }
        // Written over the version read, and only that one.
        remote::files::write(
            *link,
            result.path,
            *bytes,
            read->version,
            false,
            [self, path = result.path](const auto &written) {
                if (self != nullptr && !written) {
                    emit self->notReplaced({path});
                }
            }
        );
    });
    return true;
}

} // namespace kode
