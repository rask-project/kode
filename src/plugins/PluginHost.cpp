#include "FileSearch.h"
#include "PluginHost.h"

#include "PluginProcess.h"

#include <Kode/Sdk/Workspace.h>

#include "Document.h"
#include "FileDecorations.h"
#include "OpenDocuments.h"
#include "Plugins.h"
#include "TextDocument.h"
#include "format/TextDiff.h"
#include "remote/Files.h"
#include "remote/Hosts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFuture>
#include <QPromise>
#include <QQmlEngine>
#include <QSaveFile>
#include <QThreadPool>

#include <algorithm>
#include <span>
#include <utility>

namespace kode
{

namespace
{

// Files::find()'s listing kept this long after the last find.
constexpr qint32 kFindIdleMs{60'000};

sdk::FileEntry entryOf(const QFileInfo &info)
{
    return sdk::FileEntry{
        .name = info.fileName(),
        .size = info.isDir() ? -1 : info.size(),
        .flags = (info.isDir() ? sdk::FileEntry::Folder : 0U) | (info.exists() ? sdk::FileEntry::Exists : 0U),
    };
}

sdk::FileEntry entryOf(const remote::files::Entry &entry)
{
    return sdk::FileEntry{
        .name = entry.name.section(QLatin1Char('/'), -1),
        .size = entry.isFolder() ? -1 : entry.version.size,
        .flags = (entry.isFolder() ? sdk::FileEntry::Folder : 0U) |
                 (entry.type != QLatin1String("missing") ? sdk::FileEntry::Exists : 0U),
    };
}

std::expected<QByteArray, QString> readLocal(const QString &path)
{
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected{file.errorString()};
    }
    return file.readAll();
}

std::expected<void, QString> writeLocal(const QString &path, const QByteArray &bytes)
{
    if (!QDir{}.mkpath(QFileInfo{path}.absolutePath())) {
        return std::unexpected{QObject::tr("Could not make the folder of %1.").arg(path)};
    }
    QSaveFile file{path};
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        return std::unexpected{file.errorString()};
    }
    return {};
}

std::expected<QList<sdk::FileEntry>, QString> listLocal(const QString &path)
{
    const QDir folder{path};
    if (!folder.exists()) {
        return std::unexpected{QObject::tr("%1 is not a folder.").arg(path)};
    }
    QList<sdk::FileEntry> entries;
    for (const QFileInfo &info :
         folder.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name | QDir::DirsFirst)) {
        entries.emplace_back(entryOf(info));
    }
    return entries;
}

// `work` on a worker, `done` with its result on the GUI thread unless
// `context` (or, without one, the host) is gone by then.
template <typename Result>
void runLocal(QObject &host, const QObject *context, std::function<Result()> work, std::function<void(Result)> done)
{
    QPromise<Result> promise;
    QFuture<Result> future{promise.future()};
    QThreadPool::globalInstance()->start([promise = std::move(promise), work = std::move(work)]() mutable {
        promise.start();
        promise.addResult(work());
        promise.finish();
    });
    const QPointer<const QObject> guard{context != nullptr ? context : &host};
    future.then(&host, [guard, done = std::move(done)](Result result) {
        if (guard != nullptr) {
            done(std::move(result));
        }
    });
}

// `done`, unless `context` (when given) is gone by then.
template <typename Result> class Guarded
{
public:
    Guarded(const QObject *context, std::function<void(Result)> done)
        : m_guard{context != nullptr ? context : &remote::Hosts::shared()}
        , m_done{std::move(done)}
    {}

    void operator()(Result result) const
    {
        if (m_guard != nullptr) {
            m_done(std::move(result));
        }
    }

private:
    QPointer<const QObject> m_guard;
    std::function<void(Result)> m_done;
};

qsizetype offsetOf(const TextBuffer &buffer, qint64 line, qint64 column)
{
    return buffer.lineStart(line) + std::clamp<qsizetype>(column, 0, buffer.lineLength(line));
}

// A plugin's problems as the editor's diagnostics, those past the text left out.
QList<TextDocument::Diagnostic>
diagnosticsOf(const TextBuffer &buffer, const QString &source, const QList<sdk::Problem> &problems)
{
    QList<TextDocument::Diagnostic> diagnostics;
    for (const sdk::Problem &problem : problems) {
        if (problem.line < 0 || problem.line >= buffer.lineCount()) {
            continue;
        }
        const qsizetype start{offsetOf(buffer, problem.line, problem.column)};
        const bool ended{
            problem.endLine > problem.line || (problem.endLine == problem.line && problem.endColumn >= problem.column)
        };
        const qsizetype end{
            ended ? offsetOf(buffer, std::min<qint64>(problem.endLine, buffer.lineCount() - 1), problem.endColumn)
                  : buffer.lineStart(problem.line) + buffer.lineLength(problem.line)
        };
        diagnostics.emplace_back(TextDocument::Diagnostic{
            .message = problem.message,
            .source = source,
            .code = problem.code,
            .link = problem.link,
            .fixes = {},
            .start = start,
            .end = std::max(start, end),
            .severity = std::clamp<qint64>(problem.severity, sdk::Problem::Error, sdk::Problem::Hint),
        });
    }
    return diagnostics;
}

// `ready` with the connection of `url`'s host once online, or why not.
void withHost(const QUrl &url, const QObject *context, remote::Host::Ready ready)
{
    remote::Host *const host{remote::Hosts::shared().forUrl(url)};
    if (host == nullptr) {
        ready(std::unexpected{QObject::tr("This is not a host Kode can reach.")});
        return;
    }
    host->whenOnline(context != nullptr ? context : host, std::move(ready));
}

} // namespace

PluginHost::PluginHost(OpenDocuments &documents, QQmlEngine *engine, QObject *parent)
    : sdk::Host{parent}
    , m_open{&documents}
{
    m_plugins = std::make_unique<Plugins>(*this, engine);
    connect(m_plugins.get(), &Plugins::settingChanged, this, &PluginHost::settingChanged);
    connect(m_plugins.get(), &Plugins::contributionsChanged, this, &PluginHost::pushContributions);
    connect(&documents, &OpenDocuments::documentsChanged, this, &PluginHost::sync);
    connect(
        documents.languageServers(),
        &lsp::LanguageServers::buildFolderChanged,
        this,
        &PluginHost::buildFolderChanged
    );
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &path) {
        emit fileChanged(QUrl::fromLocalFile(path));
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
        // A file replaced (renamed over: git's lock files) is no longer watched: again, while wanted.
        if (!m_watcher.files().contains(path) && QFileInfo::exists(path) &&
            m_watched.contains(QUrl::fromLocalFile(path))) {
            m_watcher.addPath(path);
        }
        emit fileChanged(QUrl::fromLocalFile(path));
    });
    m_findIdle.setSingleShot(true);
    m_findIdle.setInterval(kFindIdleMs);
    connect(&m_findIdle, &QTimer::timeout, this, [this]() { m_fileSearch.reset(); });
    documents.setViewers(
        [plugins = m_plugins.get()](const QUrl &file) { return plugins->viewerFor(file); },
        [plugins = m_plugins.get()](const QUrl &file) { return plugins->previewFor(file); }
    );
    sync();
}

PluginHost::~PluginHost()
{
    if (!m_open.isNull()) {
        m_open->setViewers({}, {});
    }
}

PluginHost *PluginHost::create(QQmlEngine *engine, QJSEngine * /*scriptEngine*/)
{
    auto *const documents{engine->singletonInstance<OpenDocuments *>("Kode", "OpenDocuments")};
    // The engine owns its singletons.
    return std::make_unique<PluginHost>(*documents, engine).release();
}

void PluginHost::setActiveDocument(Document *document)
{
    if (m_active == document) {
        return;
    }
    m_active = document;
    emit activeDocumentChanged();
}

void PluginHost::setActiveView(sdk::ViewRef *view)
{
    if (m_activeView == view) {
        return;
    }
    m_activeView = view;
    emit activeViewChanged();
}

void PluginHost::setActiveFolder(const QUrl &folder)
{
    if (m_folder == folder) {
        return;
    }
    m_folder = folder;
    emit activeFolderChanged();
}

sdk::DocumentRef *PluginHost::refFor(const Document *document)
{
    if (document == nullptr) {
        return nullptr;
    }
    if (!m_ids.contains(document)) {
        sync();
    }
    const sdk::Workspace *const workspace{sdk::Workspace::shared()};
    return workspace != nullptr ? workspace->documentWithId(idOf(document)) : nullptr;
}

void PluginHost::pushContributions()
{
    QVariantList servers;
    QVariantList formatters;
    QVariantList linters;
    m_plugins->contributedTools(servers, formatters, linters);
    if (m_open.isNull()) {
        return;
    }
    m_open->languageServers()->setPluginServers(servers);
    m_open->formatters()->setPluginFormatters(formatters);
    m_open->linters()->setPluginLinters(linters);
}

void PluginHost::sync()
{
    QSet<const Document *> open;
    for (const QVariant &value : m_open->documents()) {
        auto *const document{value.value<Document *>()};
        // A comparison or a text as it was is Kode's: no text for plugins.
        if (document->comparison() != nullptr || document->textDocument()->readOnly()) {
            continue;
        }
        open.insert(document);
        if (!m_ids.contains(document)) {
            const quint64 id{m_next++};
            m_ids.insert(document, id);
            m_documents.insert(id, document);
            follow(document, id);
            showProblems(*document);
            emit documentOpened(id);
        }
    }
    const QList<const Document *> known{m_ids.keys()};
    for (const Document *const document : known) {
        if (open.contains(document)) {
            continue;
        }
        const quint64 id{m_ids.take(document)};
        if (Document *const gone{m_documents.take(id).data()}; gone != nullptr) {
            disconnect(gone, nullptr, this, nullptr);
            disconnect(gone->textDocument(), nullptr, this, nullptr);
        }
        emit documentClosed(id);
    }
}

void PluginHost::followEdits()
{
    if ((m_flags & FollowingEdits) != 0U) {
        return;
    }
    m_flags |= FollowingEdits;
    for (auto document{m_documents.cbegin()}; document != m_documents.cend(); ++document) {
        if (document.value() != nullptr) {
            followEdits(document.value(), document.key());
        }
    }
}

void PluginHost::followEdits(Document *document, quint64 id)
{
    const auto edited{[this, id]() { emit documentEdited(id); }};
    const TextDocument *const text{document->textDocument()};
    connect(text, &TextDocument::replaced, this, edited);
    connect(text, &TextDocument::reset, this, edited);
}

void PluginHost::follow(Document *document, quint64 id)
{
    const auto state{[this, id]() { emit documentStateChanged(id); }};
    if ((m_flags & FollowingEdits) != 0U) {
        followEdits(document, id);
    }
    connect(document->textDocument(), &TextDocument::syntaxChanged, this, state);
    connect(document->textDocument(), &TextDocument::diagnosticsChanged, this, [this, id]() {
        emit documentProblemsChanged(id);
    });
    // New text (loaded, reloaded) drops every diagnostic: the plugins' again.
    connect(document->textDocument(), &TextDocument::reset, this, [this, document]() { showProblems(*document); });
    connect(document, &Document::loadingChanged, this, [this, document]() { showProblems(*document); });
    connect(document, &Document::fileUrlChanged, this, [this, document]() { showProblems(*document); });
    connect(
        document->textDocument(),
        &TextDocument::actionActivated,
        this,
        [this, id](qsizetype line, const QString &key) { emit documentActionTriggered(id, line, key); }
    );
    connect(document, &Document::fileUrlChanged, this, state);
    connect(document, &Document::modifiedChanged, this, state);
    connect(document, &Document::loadingChanged, this, state);
    connect(document, &Document::saved, this, [this, id]() { emit documentSaved(id); });
}

QList<quint64> PluginHost::documents() const
{
    QList<quint64> ids;
    for (const QVariant &value : m_open->documents()) {
        if (const quint64 id{idOf(value.value<Document *>())}; id != 0) {
            ids.emplace_back(id);
        }
    }
    return ids;
}

sdk::Host::DocumentState PluginHost::documentState(quint64 id) const
{
    Document *const document{this->document(id)};
    if (document == nullptr) {
        return {};
    }
    return DocumentState{
        .url = document->fileUrl(),
        .name = document->fileName(),
        .syntax = document->textDocument()->syntax(),
        .flags =
            (document->modified() ? DocumentState::Modified : 0U) | (document->loading() ? DocumentState::Loading : 0U),
    };
}

qint64 PluginHost::length(quint64 id) const
{
    Document *const document{this->document(id)};
    return document != nullptr ? document->textDocument()->length() : 0;
}

qint64 PluginHost::lineCount(quint64 id) const
{
    Document *const document{this->document(id)};
    return document != nullptr ? document->textDocument()->buffer().lineCount() : 0;
}

QString PluginHost::text(quint64 id, qint64 position, qint64 count) const
{
    Document *const document{this->document(id)};
    return document != nullptr ? document->textDocument()->buffer().text(position, count) : QString{};
}

QString PluginHost::line(quint64 id, qint64 line) const
{
    Document *const document{this->document(id)};
    return document != nullptr ? document->textDocument()->buffer().line(line) : QString{};
}

qint64 PluginHost::lineAt(quint64 id, qint64 position) const
{
    Document *const document{this->document(id)};
    return document != nullptr ? document->textDocument()->buffer().lineAt(position) : 0;
}

QList<sdk::Problem> PluginHost::problems(quint64 id) const
{
    Document *const document{this->document(id)};
    if (document == nullptr) {
        return {};
    }
    const TextDocument &text{*document->textDocument()};
    const TextBuffer &buffer{text.buffer()};
    const auto place{[&buffer](qsizetype position) {
        const qsizetype line{buffer.lineAt(std::clamp<qsizetype>(position, 0, buffer.length()))};
        return std::pair{qint64{line}, qint64{position - buffer.lineStart(line)}};
    }};
    QList<sdk::Problem> problems;
    std::ranges::transform(
        document->textDocument()->diagnostics(),
        std::back_inserter(problems),
        [&place](const TextDocument::Diagnostic &diagnostic) {
            const auto [line, column]{place(diagnostic.start)};
            const auto [endLine, endColumn]{place(diagnostic.end)};
            return sdk::Problem{
                .message = diagnostic.message,
                .code = diagnostic.code,
                .link = diagnostic.link,
                .line = line,
                .column = column,
                .endLine = endLine,
                .endColumn = endColumn,
                .severity = diagnostic.severity,
            };
        }
    );
    return problems;
}

qint64 PluginHost::lineStart(quint64 id, qint64 line) const
{
    Document *const document{this->document(id)};
    return document != nullptr ? document->textDocument()->buffer().lineStart(line) : 0;
}

bool PluginHost::applyEdits(quint64 id, const QList<sdk::Edit> &edits)
{
    Document *const document{this->document(id)};
    if (document == nullptr || document->loading()) {
        return false;
    }
    QList<TextDocument::Change> changes;
    changes.reserve(edits.size());
    std::ranges::transform(edits, std::back_inserter(changes), [](const sdk::Edit &edit) {
        return TextDocument::Change{
            .range = TextDocument::Range{.position = edit.position, .count = edit.count},
            .text = edit.text,
        };
    });
    TextDocument *const text{document->textDocument()};
    text->replaceEach(changes, text->place().caret);
    return true;
}

bool PluginHost::save(quint64 id)
{
    Document *const document{this->document(id)};
    return document != nullptr && !document->fileUrl().isEmpty() && document->save();
}

TextDocument *PluginHost::textOf(quint64 id) const
{
    Document *const document{this->document(id)};
    return document != nullptr ? document->textDocument() : nullptr;
}

void PluginHost::setProblems(const QString &source, const QUrl &file, const QList<sdk::Problem> &problems)
{
    if (problems.isEmpty()) {
        if (const auto found{m_problems.find(source)}; found != m_problems.end()) {
            found->remove(file);
        }
    } else {
        m_problems[source].insert(file, problems);
    }
    for (const QPointer<Document> &document : std::as_const(m_documents)) {
        if (document != nullptr && document->fileUrl() == file && !document->loading()) {
            const TextBuffer &buffer{document->textDocument()->buffer()};
            document->textDocument()->setSourceDiagnostics(source, diagnosticsOf(buffer, source, problems));
        }
    }
}

void PluginHost::clearProblems(const QString &source)
{
    const QHash<QUrl, QList<sdk::Problem>> files{m_problems.take(source)};
    for (const QPointer<Document> &document : std::as_const(m_documents)) {
        if (document != nullptr && files.contains(document->fileUrl())) {
            document->textDocument()->setSourceDiagnostics(source, {});
        }
    }
}

void PluginHost::showProblems(Document &document) const
{
    if (document.loading()) {
        return;
    }
    TextDocument *const text{document.textDocument()};
    for (auto source{m_problems.cbegin()}; source != m_problems.cend(); ++source) {
        text->setSourceDiagnostics(
            source.key(),
            diagnosticsOf(text->buffer(), source.key(), source.value().value(document.fileUrl()))
        );
    }
}

void PluginHost::setMarks(quint64 id, const QList<sdk::LineMark> &marks, QObject *tip)
{
    TextDocument *const text{textOf(id)};
    if (text == nullptr) {
        return;
    }
    QList<quint8> lines;
    for (const sdk::LineMark &mark : marks) {
        const qint64 count{
            (mark.kind & (sdk::LineMark::RemovedAbove | sdk::LineMark::RemovedBelow)) != 0U ? 1 : mark.count
        };
        if (mark.line < 0 || count <= 0) {
            continue;
        }
        if (lines.size() < mark.line + count) {
            lines.resize(mark.line + count, 0U);
        }
        for (quint8 &line : std::span{lines}.subspan(mark.line, count)) {
            line |= static_cast<quint8>(mark.kind);
        }
    }
    text->decorations().setMarks(std::move(lines), tip);
    emit text->decorationsChanged();
}

void PluginHost::setLabels(
    quint64 id,
    const QList<sdk::LineLabel> &labels,
    const QList<sdk::LabelRun> &runs,
    qint64 editedLabel,
    QObject *tip
)
{
    TextDocument *const text{textOf(id)};
    if (text == nullptr) {
        return;
    }
    QList<Decorations::Label> made;
    made.reserve(labels.size());
    std::ranges::transform(labels, std::back_inserter(made), [](const sdk::LineLabel &label) {
        return Decorations::Label{
            .key = label.key,
            .annotation = label.annotation,
            .column = label.column,
            .color = QColor::fromString(label.color)
        };
    });
    QList<qint32> lines;
    for (const sdk::LabelRun &run : runs) {
        if (run.line < 0 || run.count <= 0 || run.label < 0 || run.label >= labels.size()) {
            continue;
        }
        if (lines.size() < run.line + run.count) {
            lines.resize(run.line + run.count, -1);
        }
        std::ranges::fill(std::span{lines}.subspan(run.line, run.count), static_cast<qint32>(run.label));
    }
    const bool edited{editedLabel >= 0 && editedLabel < labels.size()};
    text->decorations()
        .setLabels(std::move(made), std::move(lines), edited ? static_cast<qint32>(editedLabel) : -1, tip);
    emit text->decorationsChanged();
}

void PluginHost::setBands(quint64 id, const QList<sdk::LineBand> &bands)
{
    TextDocument *const text{textOf(id)};
    if (text == nullptr) {
        return;
    }
    QList<Decorations::Band> made;
    made.reserve(bands.size());
    std::ranges::transform(bands, std::back_inserter(made), [](const sdk::LineBand &band) {
        return Decorations::Band{.first = band.line, .count = band.count, .color = QColor::fromString(band.color)};
    });
    text->decorations().setBands(std::move(made));
    emit text->decorationsChanged();
}

void PluginHost::setActions(quint64 id, const QList<sdk::LineAction> &actions)
{
    TextDocument *const text{textOf(id)};
    if (text == nullptr) {
        return;
    }
    QList<Decorations::Action> made;
    made.reserve(actions.size());
    std::ranges::transform(actions, std::back_inserter(made), [](const sdk::LineAction &action) {
        return Decorations::Action{
            .key = action.key,
            .text = action.text,
            .color = QColor::fromString(action.color),
            .line = action.line
        };
    });
    text->decorations().setActions(std::move(made));
    emit text->decorationsChanged();
}

bool PluginHost::labelColumn(quint64 id) const
{
    const TextDocument *const text{textOf(id)};
    return text != nullptr && text->decorations().columnWanted();
}

void PluginHost::setLabelColumn(quint64 id, bool shown)
{
    TextDocument *const text{textOf(id)};
    if (text == nullptr) {
        return;
    }
    text->decorations().setColumnShown(shown);
    emit text->decorationsChanged();
}

void PluginHost::open(const QUrl &file, qint32 line, qint32 column)
{
    emit openRequested(file, line, column);
}

void PluginHost::preview(const QUrl &file, qint32 line)
{
    // A folder (an agent's listing, followed): nothing to show in a split.
    if (!m_open->isFolder(file)) {
        emit previewRequested(file, line);
    }
}

void PluginHost::openFolder(const QUrl &folder, bool here)
{
    emit folderOpenRequested(folder, here);
}

void PluginHost::closeFolder(const QUrl &folder)
{
    emit folderCloseRequested(folder);
}

void PluginHost::followMove(const QUrl &from, const QUrl &to)
{
    m_open->fileMoved(from, to);
    emit folderMoved(from, to);
}

void PluginHost::setBuildFolder(const QUrl &folder, const QUrl &build)
{
    m_open->languageServers()->setBuildFolder(folder, build);
}

void PluginHost::setToolCommand(const QUrl &folder, const QStringList &prefix)
{
    m_open->languageServers()->setToolCommand(folder, prefix);
}

QUrl PluginHost::buildFolder(const QUrl &folder) const
{
    return m_open->languageServers()->buildFolder(folder);
}

void PluginHost::finishFolderClose(const QUrl &folder, bool closed)
{
    emit folderClosed(folder, closed);
}

void PluginHost::compare(const QUrl &file, const QString &before, const QString &after, const QStringList &titles)
{
    if (Document *const document{m_open->compare(file, before, after, titles)}; document != nullptr) {
        emit showRequested(document);
    }
}

void PluginHost::review(const QUrl &file, const QString &before, const QString &after, const QStringList &titles)
{
    Document *const document{m_open->review(file, before, after, titles)};
    if (document == nullptr || document->comparison() == nullptr) {
        return;
    }
    connect(document->comparison(), &Comparison::reviewCompleted, this, &PluginHost::reviewed, Qt::UniqueConnection);
    emit showRequested(document);
}

void PluginHost::notify(const QString &title, const QString &body, const QString &tag)
{
    emit notificationRequested(title, body, tag);
}

void PluginHost::activateNotification(const QString &tag)
{
    emit notificationActivated(tag);
}

void PluginHost::reviewed(const QUrl &file, const QString &text, const QList<format::LineChange> &rejected)
{
    QList<sdk::LineChange> changes;
    changes.reserve(rejected.size());
    std::ranges::transform(rejected, std::back_inserter(changes), [](const format::LineChange &change) {
        return sdk::LineChange{
            .before = change.before,
            .beforeCount = change.beforeCount,
            .after = change.after,
            .afterCount = change.afterCount,
        };
    });
    emit reviewCompleted(file, text, changes);
}

void PluginHost::merge(const QUrl &file, const QString &text)
{
    Document *const document{m_open->merge(file, text)};
    if (document == nullptr || document->merge() == nullptr) {
        return;
    }
    connect(document->merge(), &Merge::completed, this, &PluginHost::mergeCompleted, Qt::UniqueConnection);
    emit showRequested(document);
}

void PluginHost::openText(const QUrl &file, const QString &text, const QString &title)
{
    if (Document *const document{m_open->showText(file, text, title)}; document != nullptr) {
        emit showRequested(document);
    }
}

QString PluginHost::shellCommand(const QUrl &folder) const
{
    return remote::Hosts::shared().loginShellCommand(folder);
}

bool PluginHost::runCommand(const QString &command, const QUrl &target)
{
    return m_plugins->run(command, target);
}

void PluginHost::setEditorFontFamily(const QString &family)
{
    if (m_fontFamily == family) {
        return;
    }
    m_fontFamily = family;
    emit editorFontChanged();
}

void PluginHost::setEditorFontSize(qint32 size)
{
    if (m_fontSize == size) {
        return;
    }
    m_fontSize = size;
    emit editorFontChanged();
}

void PluginHost::openNew(const QString &text, const QString &syntax)
{
    Document *const document{m_open->create()};
    TextDocument *const content{document->textDocument()};
    content->setSyntax(syntax);
    // An edit, not the text it was read with: unsaved until saved.
    content->replace(0, 0, text, false, {});
    emit showRequested(document);
}

void PluginHost::watch(const QUrl &url)
{
    if (++m_watched[url] > 1) {
        return;
    }
    if (url.isLocalFile()) {
        if (QFileInfo::exists(url.toLocalFile())) {
            m_watcher.addPath(url.toLocalFile());
        }
        return;
    }
    if (remote::Host *const host{remote::Hosts::shared().forUrl(url)}) {
        host->watch(url.path());
        connect(host, &remote::Host::changed, this, &PluginHost::hostChanged, Qt::UniqueConnection);
    }
}

void PluginHost::unwatch(const QUrl &url)
{
    const auto watched{m_watched.find(url)};
    if (watched == m_watched.end() || --watched.value() > 0) {
        return;
    }
    m_watched.erase(watched);
    if (url.isLocalFile()) {
        m_watcher.removePath(url.toLocalFile());
        return;
    }
    if (remote::Host *const host{remote::Hosts::shared().forUrl(url)}) {
        host->unwatch(url.path());
    }
}

void PluginHost::hostChanged(const QString &path)
{
    const QObject *const host{sender()};
    const QList<QUrl> watched{m_watched.keys()};
    for (const QUrl &url : watched) {
        if (!url.isLocalFile() && url.path() == path && remote::Hosts::shared().forUrl(url) == host) {
            emit fileChanged(url);
        }
    }
}

void PluginHost::readFile(const QUrl &file, const QObject *context, BytesRead done)
{
    using Result = std::expected<QByteArray, QString>;
    if (file.isLocalFile()) {
        runLocal<Result>(*this, context, [path = file.toLocalFile()]() { return readLocal(path); }, std::move(done));
        return;
    }
    withHost(file, context, [path = file.path(), done = Guarded<Result>{context, std::move(done)}](auto connection) {
        if (!connection) {
            done(Result{std::unexpected{connection.error()}});
            return;
        }
        remote::files::read(connection->get(), path, [done](auto read) {
            done(read ? Result{std::move(read->bytes)} : Result{std::unexpected{read.error().message}});
        });
    });
}

void PluginHost::writeFile(const QUrl &file, const QByteArray &bytes, const QObject *context, Written done)
{
    using Result = std::expected<void, QString>;
    if (file.isLocalFile()) {
        runLocal<Result>(
            *this,
            context,
            [path = file.toLocalFile(), bytes]() { return writeLocal(path, bytes); },
            std::move(done)
        );
        return;
    }
    withHost(
        file,
        context,
        [path = file.path(), bytes, done = Guarded<Result>{context, std::move(done)}](auto connection) {
            if (!connection) {
                done(Result{std::unexpected{connection.error()}});
                return;
            }
            remote::files::write(connection->get(), path, bytes, std::nullopt, true, [done](auto written) {
                done(written ? Result{} : Result{std::unexpected{written.error().message}});
            });
        }
    );
}

void PluginHost::stat(const QUrl &url, const QObject *context, Stated done)
{
    using Result = std::expected<sdk::FileEntry, QString>;
    if (url.isLocalFile()) {
        runLocal<Result>(
            *this,
            context,
            [path = url.toLocalFile()]() { return Result{entryOf(QFileInfo{path})}; },
            std::move(done)
        );
        return;
    }
    withHost(url, context, [path = url.path(), done = Guarded<Result>{context, std::move(done)}](auto connection) {
        if (!connection) {
            done(Result{std::unexpected{connection.error()}});
            return;
        }
        remote::files::stat(connection->get(), {path}, [done](auto entries) {
            if (!entries || entries->isEmpty()) {
                done(Result{std::unexpected{entries ? QString{} : entries.error().message}});
                return;
            }
            done(Result{entryOf(entries->constFirst())});
        });
    });
}

void PluginHost::trash(const QUrl &url, const QObject *context, Written done)
{
    using Result = std::expected<void, QString>;
    if (url.isLocalFile()) {
        runLocal<Result>(
            *this,
            context,
            [path = url.toLocalFile()]() {
                return QFile::moveToTrash(path)
                           ? Result{}
                           : Result{std::unexpected{
                                 tr("“%1” could not be moved to the Trash.").arg(QFileInfo{path}.fileName())
                             }};
            },
            std::move(done)
        );
        return;
    }
    withHost(url, context, [path = url.path(), done = Guarded<Result>{context, std::move(done)}](auto connection) {
        if (!connection) {
            done(Result{std::unexpected{connection.error()}});
            return;
        }
        connection->get().request(
            QStringLiteral("fs/trash"),
            {{QStringLiteral("path"), path}},
            [done](const remote::Connection::Result &trashed) {
                done(trashed ? Result{} : Result{std::unexpected{trashed.error().message}});
            }
        );
    });
}

void PluginHost::decorateFiles(const QUrl &folder, const QList<sdk::FileDecoration> &files)
{
    QList<FileDecorations::File> decorations;
    decorations.reserve(files.size());
    std::ranges::transform(files, std::back_inserter(decorations), [](const sdk::FileDecoration &file) {
        return FileDecorations::File{
            .path = file.path,
            .letter = file.letter,
            .color = QColor::fromString(file.color),
            .flags = (file.flags & sdk::FileDecoration::Dimmed) != 0U ? FileDecorations::Dimmed : 0U,
        };
    });
    FileDecorations::shared().set(folder, decorations);
}

void PluginHost::diffLines(
    const QString &before,
    const QString &after,
    const QObject *context,
    std::function<void(QList<sdk::LineChange>)> done
)
{
    runLocal<QList<sdk::LineChange>>(
        *this,
        context,
        [before, after] {
            QList<sdk::LineChange> changes;
            for (const format::LineChange &change : format::lineDiff(before, after)) {
                changes.append({
                    .before = change.before,
                    .beforeCount = change.beforeCount,
                    .after = change.after,
                    .afterCount = change.afterCount,
                });
            }
            return changes;
        },
        std::move(done)
    );
}

void PluginHost::findFiles(
    const QUrl &folder,
    const QString &query,
    qint32 limit,
    const QObject *context,
    const std::function<void(QList<QUrl>)> &done
)
{
    if (m_findDone) {
        std::exchange(m_findDone, {})({});
    }
    if (m_fileSearch == nullptr) {
        m_fileSearch = std::make_unique<FileSearch>();
        connect(m_fileSearch.get(), &FileSearch::modelReset, this, &PluginHost::answerFind);
    }
    m_findIdle.start();
    const bool same{m_fileSearch->folder() == folder && m_fileSearch->query() == query && m_fileSearch->active()};
    // Set up first: a search not yet active filters at once, before it has listed.
    m_fileSearch->setFolder(folder);
    m_fileSearch->setActive(true);
    m_fileSearch->setQuery(query);
    m_findDone = done;
    m_findContext = context;
    m_flags = context != nullptr ? (m_flags | FindGuarded) : (m_flags & ~FindGuarded);
    m_findLimit = limit;
    // Nothing new to filter: the matches stand.
    if (same && !m_fileSearch->listing()) {
        answerFind();
    }
}

void PluginHost::answerFind()
{
    if (!m_findDone || m_fileSearch == nullptr || m_fileSearch->listing()) {
        return;
    }
    QList<QUrl> found;
    const auto count{static_cast<qint32>(std::min<qint64>(m_fileSearch->count(), m_findLimit))};
    found.reserve(count);
    for (qint32 row{0}; row < count; ++row) {
        found.append(m_fileSearch->fileAt(row));
    }
    const auto done{std::exchange(m_findDone, {})};
    if ((m_flags & FindGuarded) == 0U || m_findContext != nullptr) {
        done(std::move(found));
    }
}

void PluginHost::list(const QUrl &folder, const QObject *context, Listed done)
{
    using Result = std::expected<QList<sdk::FileEntry>, QString>;
    if (folder.isLocalFile()) {
        runLocal<Result>(*this, context, [path = folder.toLocalFile()]() { return listLocal(path); }, std::move(done));
        return;
    }
    withHost(
        folder,
        context,
        [path = folder.path(), done = Guarded<Result>{context, std::move(done)}](auto connection) {
            if (!connection) {
                done(Result{std::unexpected{connection.error()}});
                return;
            }
            remote::files::list(connection->get(), path, [done](auto entries) {
                if (!entries) {
                    done(Result{std::unexpected{entries.error().message}});
                    return;
                }
                QList<sdk::FileEntry> listed;
                listed.reserve(entries->size());
                std::ranges::transform(*entries, std::back_inserter(listed), [](const remote::files::Entry &entry) {
                    return entryOf(entry);
                });
                done(Result{std::move(listed)});
            });
        }
    );
}

sdk::Host::PluginInfo PluginHost::pluginFor(const QUrl &source) const
{
    const qsizetype index{m_plugins->indexOfModule(source)};
    const plugins::Manifest *const manifest{m_plugins->manifest(index)};
    if (manifest == nullptr) {
        return {};
    }
    return PluginInfo{
        .id = manifest->id,
        .name = manifest->name,
        .version = manifest->version,
        .folder = m_plugins->folder(index),
    };
}

QObject *PluginHost::service(const QString &plugin) const
{
    return m_plugins->service(plugin);
}

QVariant PluginHost::setting(const QString &plugin, const QString &key) const
{
    return m_plugins->setting(plugin, key);
}

void PluginHost::setSetting(const QString &plugin, const QString &key, const QVariant &value)
{
    m_plugins->setSetting(plugin, key, value);
}

void PluginHost::showPage(const QString &place)
{
    emit pageRequested(place);
}

void PluginHost::hidePage(const QString &place, const QUrl &folder)
{
    emit pageHideRequested(place, folder);
}

void PluginHost::setActivity(const QString &key, const QString &text)
{
    if (text.isEmpty() ? m_activities.remove(key) == 0 : m_activities.value(key) == text) {
        return;
    }
    if (!text.isEmpty()) {
        m_activities.insert(key, text);
    }
    emit activitiesChanged();
}

void PluginHost::setBadge(const QString &place, const QUrl &folder, const QString &text)
{
    m_plugins->setBadge(place, folder, text);
}

void PluginHost::setContext(const QString &key, const QString &value)
{
    m_plugins->setContext(key, value);
}

void PluginHost::registerCommand(sdk::Command &command)
{
    m_plugins->registerCommand(command);
}

std::unique_ptr<sdk::ProcessRun> PluginHost::startProcess(sdk::Process &process)
{
    if (m_open == nullptr) {
        return startPluginProcess(process, QStringList{});
    }
    return startPluginProcess(process, *m_open->languageServers());
}

} // namespace kode
