#include "OpenDocuments.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QQmlEngine>
#include <QTimer>

#include "FileTypes.h"
#include "TextCodec.h"

#include <algorithm>

namespace kode
{

namespace
{

const QString commandScheme{QStringLiteral("kode")};

// A `kode:///path` URL as the file it names.
QUrl localFile(const QUrl &url)
{
    if (url.scheme() != commandScheme || !url.path().startsWith(QLatin1Char('/'))) {
        return url;
    }
    return QUrl::fromLocalFile(QDir::cleanPath(url.path()));
}

// A package as the Finder sends it (`…/kode.icon/`), named as a file.
QUrl withoutSlash(const QUrl &url)
{
    if (url.path().size() <= 1 || !url.path().endsWith(u'/')) {
        return url;
    }
    return url.adjusted(QUrl::StripTrailingSlash);
}

// Not text: a NUL byte in its first 8000 bytes (as git tells), or a type the
// system knows as not text (PDF…) and bytes that are not UTF-8 (a TypeScript
// .ts is an MPEG stream to the system).
bool isBinaryFile(const QString &path)
{
    constexpr qint64 headSize{8000};
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray head{file.read(headSize)};
    return codec::isBinary(head) || (isKnownNonTextType(path) && !codec::isUtf8Prefix(head));
}

QVariantList toList(const std::vector<Document *> &documents)
{
    QVariantList list;
    list.reserve(static_cast<qsizetype>(documents.size()));
    std::ranges::transform(documents, std::back_inserter(list), [](Document *document) {
        return QVariant::fromValue(document);
    });
    return list;
}

} // namespace

OpenDocuments::OpenDocuments(QObject *parent) : QObject(parent)
{
    // A modified document closed (its changes discarded) counts too.
    connect(this, &OpenDocuments::documentsChanged, this, &OpenDocuments::anyModifiedChanged);
    connect(&m_languageServers, &lsp::LanguageServers::locationsFound, this, &OpenDocuments::locationsFound);
    connect(&m_languageServers, &lsp::LanguageServers::referencesFound, this, &OpenDocuments::referencesFound);
    connect(&m_languageServers, &lsp::LanguageServers::codeActionsFound, this, &OpenDocuments::codeActionsFound);
    // An edit to a file not open (a fix across files): opened for it.
    m_languageServers.setOpener([this](const QUrl &file) { return open(file); });
    // A project's fix made in a document open on that file, else on disk.
    // Its path is the file system's (canonical); a document's may go through a link.
    m_linters.setDocumentFinder([this](const QString &path) {
        const auto found{std::ranges::find_if(m_documents, [&path](const Pointer &document) {
            return pathOf(document.get()) == path;
        })};
        return found != m_documents.end() ? found->get() : nullptr;
    });
    connect(&m_linters, &lint::Linters::fixedInDocument, this, [this](Document *document, const auto &lines) {
        m_formatters.formatFixed(*document, lines);
    });
    connect(&m_linters, &lint::Linters::fixedOnDisk, this, &OpenDocuments::formatOnDisk);
    connect(&m_formatters, &format::Formatters::formatted, this, [this](Document *document) {
        if (std::ranges::any_of(m_formatting, [document](const Pointer &each) { return each.get() == document; })) {
            document->save();
        }
    });
    connect(&m_formatters, &format::Formatters::formatFailed, this, &OpenDocuments::doneFormatting);
    // The linter's findings shown in the documents of their files.
    connect(&m_linters, &lint::Linters::filesLinted, this, [this](const QStringList &files) {
        for (const Pointer &document : m_documents) {
            const QString path{pathOf(document.get())};
            if (!path.isEmpty() && (files.isEmpty() || files.contains(path))) {
                showFindings(document.get());
            }
        }
    });
}

QString OpenDocuments::pathOf(const Document *document)
{
    return lint::Linters::fileKey(document->fileUrl());
}

void OpenDocuments::showFindings(Document *document) const
{
    const QString path{pathOf(document)};
    if (path.isEmpty() || document->loading()) {
        return;
    }
    TextDocument *const text{document->textDocument()};
    if (auto diagnostics{m_linters.diagnosticsFor(path, *text)}) {
        text->setLintDiagnostics(std::move(*diagnostics));
    }
}

void OpenDocuments::lintOpened(Document *document)
{
    if (document->loading()) {
        return;
    }
    showFindings(document);
    m_linters.lintFile(pathOf(document));
}

qint32 OpenDocuments::requestCodeActions(Document *document, qint64 start, qint64 end)
{
    return m_languageServers.requestCodeActions(document, std::min(start, end), std::max(start, end));
}

void OpenDocuments::applyCodeAction(qint32 ticket, qint32 index)
{
    m_languageServers.applyCodeAction(ticket, index);
}

qint32 OpenDocuments::findReferences(Document *document, qint64 position)
{
    return m_languageServers.findReferences(document, position);
}

qint32 OpenDocuments::findDefinition(Document *document, qint64 position)
{
    return m_languageServers.findDefinition(document, position);
}

qint32 OpenDocuments::switchHeaderSource(Document *document)
{
    return m_languageServers.switchHeaderSource(document);
}

OpenDocuments::~OpenDocuments() = default;

QVariantList OpenDocuments::documents() const
{
    std::vector<Document *> documents;
    std::ranges::transform(m_documents, std::back_inserter(documents), &Pointer::get);
    return toList(documents);
}

QVariantList OpenDocuments::sortedDocuments() const
{
    std::vector<Document *> documents;
    std::ranges::transform(m_documents, std::back_inserter(documents), &Pointer::get);
    std::ranges::sort(documents, [](const Document *a, const Document *b) {
        return a->fileName().localeAwareCompare(b->fileName()) < 0;
    });
    return toList(documents);
}

QHash<QString, QString> OpenDocuments::textsUnder(const QString &folder) const
{
    const QString prefix{QDir::cleanPath(folder) + u'/'};
    QHash<QString, QString> texts;
    for (const Pointer &document : m_documents) {
        const QUrl file{document->fileUrl()};
        const QString path{file.isLocalFile() ? QDir::cleanPath(file.toLocalFile()) : QString{}};
        if (!path.startsWith(prefix) || document->loading()) {
            continue;
        }
        texts.insert(path, document->textDocument()->text());
    }
    return texts;
}

Document *OpenDocuments::find(const QUrl &file) const
{
    const auto found{std::ranges::find_if(m_documents, [&file](const Pointer &document) {
        return !file.isEmpty() && document->fileUrl() == file;
    })};
    return found != m_documents.end() ? found->get() : nullptr;
}

Document *
OpenDocuments::compare(const QUrl &file, const QString &before, const QString &after, const QStringList &titles)
{
    // Its own URL: never the file's document, never read or watched as a file.
    QUrl key{file};
    key.setScheme(QStringLiteral("kode-compare"));
    key.setQuery(titles.join(u'|'), QUrl::DecodedMode);
    if (Document *const open{find(key)}; open != nullptr) {
        open->compare(key, file, before, after, titles);
        return open;
    }
    Pointer document{std::make_unique<Document>().release()};
    document->compare(key, file, before, after, titles);
    return adopt(std::move(document));
}

Document *
OpenDocuments::review(const QUrl &file, const QString &before, const QString &after, const QStringList &titles)
{
    QUrl key{file};
    key.setScheme(QStringLiteral("kode-review"));
    key.setQuery(titles.join(u'|'), QUrl::DecodedMode);
    if (Document *const open{find(key)}; open != nullptr) {
        open->review(key, file, before, after, titles);
        return open;
    }
    Pointer document{std::make_unique<Document>().release()};
    document->review(key, file, before, after, titles);
    return adopt(std::move(document));
}

Document *OpenDocuments::merge(const QUrl &file, const QString &text)
{
    QUrl key{file};
    key.setScheme(QStringLiteral("kode-merge"));
    if (Document *const open{find(key)}; open != nullptr) {
        return open;
    }
    Pointer document{std::make_unique<Document>().release()};
    document->merge(key, file, text);
    return adopt(std::move(document));
}

Document *OpenDocuments::showText(const QUrl &file, const QString &text, const QString &title)
{
    QUrl key{file};
    key.setScheme(QStringLiteral("kode-text"));
    key.setQuery(title, QUrl::DecodedMode);
    if (Document *const open{find(key)}; open != nullptr) {
        open->showText(key, text, title);
        return open;
    }
    Pointer document{std::make_unique<Document>().release()};
    document->showText(key, text, title);
    return adopt(std::move(document));
}

Document *OpenDocuments::open(const QUrl &file)
{
    const QUrl local{withoutSlash(localFile(file))};
    if (Document *const open{find(local)}) {
        return open;
    }
    Pointer document{std::make_unique<Document>().release()};
    connect(document.get(), &Document::errorOccurred, this, &OpenDocuments::errorOccurred);
    if (file.scheme() == commandScheme && local.isLocalFile() && !QFileInfo::exists(local.toLocalFile())) {
        document->startFile(local);
        return adopt(std::move(document));
    }
    // Text a plugin shows, its source a toggle away (an SVG's), before a viewer for its type (an image's).
    const QString preview{m_previewFor ? m_previewFor(local) : QString{}};
    // A plugin shows it (an image), here or on a host.
    if (const QString viewer{preview.isEmpty() && m_viewerFor ? m_viewerFor(local) : QString{}}; !viewer.isEmpty()) {
        document->view(local, viewer);
        return adopt(std::move(document));
    }
    // Not text: the system's app for it opens it, as a double click in the Finder.
    if (preview.isEmpty() && local.isLocalFile() && isBinaryFile(local.toLocalFile())) {
        QDesktopServices::openUrl(local);
        return nullptr;
    }
    document->setPreview(preview);
    if (!document->load(local)) {
        return nullptr;
    }
    return adopt(std::move(document));
}

bool OpenDocuments::isFolder(const QUrl &url) const
{
    // A package a plugin's viewer shows (an .icon) is a file, as in the Finder.
    if (m_viewerFor && !m_viewerFor(withoutSlash(url)).isEmpty()) {
        return false;
    }
    // A host's folder is named with a trailing slash (`kode ssh://box/src/`): there is no asking it here.
    if (url.scheme() == QLatin1String("ssh")) {
        return url.path().endsWith(u'/');
    }
    return url.isLocalFile() && QFileInfo{url.toLocalFile()}.isDir();
}

bool OpenDocuments::isRemote(const QUrl &url)
{
    return url.scheme() == QLatin1String("ssh");
}

QUrl OpenDocuments::recentFolder(const QUrl &folder)
{
    if (!isRemote(folder) || folder.path().endsWith(u'/')) {
        return folder;
    }
    QUrl kept{folder};
    kept.setPath(folder.path() + u'/');
    return kept;
}

QUrl OpenDocuments::linkedFile(const QUrl &from, const QString &target)
{
    const QUrl link{target.trimmed()};
    if (!link.isValid() || (link.isRelative() && from.isEmpty())) {
        return {};
    }
    QUrl file{link.isRelative() ? from.resolved(link) : link};
    if (file.scheme() != u"file" && file.scheme() != u"ssh") {
        return {};
    }
    // A heading in it: the file alone.
    file.setFragment({});
    return file;
}

QString OpenDocuments::entryName(const QUrl &url)
{
    const QString path{url.path()};
    const QString trimmed{path.size() > 1 && path.endsWith(u'/') ? path.chopped(1) : path};
    const QString name{trimmed.sliced(trimmed.lastIndexOf(u'/') + 1)};
    return name.isEmpty() ? QStringLiteral("/") : name;
}

QString OpenDocuments::recentName(const QUrl &url)
{
    return isRemote(url) ? tr("%1 — %2").arg(entryName(url), url.host()) : entryName(url);
}

QString OpenDocuments::recentLocation(const QUrl &url)
{
    const QString path{url.path()};
    const QString trimmed{path.size() > 1 && path.endsWith(u'/') ? path.chopped(1) : path};
    if (isRemote(url)) {
        return (url.userName().isEmpty() ? QString{} : url.userName() + u'@') + url.host() + u':' + trimmed;
    }
    const QString home{QDir::homePath()};
    if (trimmed == home || trimmed.startsWith(home + u'/')) {
        return u'~' + trimmed.sliced(home.size());
    }
    return trimmed;
}

void OpenDocuments::fileMoved(const QUrl &from, const QUrl &to)
{
    // By path on the same machine (this Mac, or one host): file:// and ssh:// alike.
    const QString fromPath{from.path()};
    for (const Pointer &document : m_documents) {
        const QUrl url{document->fileUrl()};
        if (url.isEmpty() || url.scheme() != from.scheme() || url.authority() != from.authority()) {
            continue;
        }
        const QString path{url.path()};
        if (path == fromPath) {
            document->followMove(to);
        } else if (path.startsWith(fromPath + QLatin1Char('/'))) {
            QUrl moved{to};
            moved.setPath(to.path() + path.mid(fromPath.size()));
            document->followMove(moved);
        }
    }
    emit documentsChanged();
}

QUrl OpenDocuments::cleanFolder(const QUrl &folder)
{
    if (isRemote(folder)) {
        QUrl clean{folder};
        clean.setPath(
            folder.path().size() > 1 && folder.path().endsWith(u'/') ? folder.path().chopped(1) : folder.path()
        );
        return clean;
    }
    if (!folder.isLocalFile()) {
        return folder;
    }
    // The real path: the Finder sends /private/tmp for /tmp, and the folder keys its session.
    const QString canonical{QFileInfo{folder.toLocalFile()}.canonicalFilePath()};
    return QUrl::fromLocalFile(canonical.isEmpty() ? QDir::cleanPath(folder.toLocalFile()) : canonical);
}

QVariantList OpenDocuments::restore(const QStringList &files)
{
    QVariantList opened;
    for (const QString &file : files) {
        const QUrl url{file};
        // A remote file is asked for: it opens if it is there (see Document).
        if ((url.isLocalFile() && QFileInfo::exists(url.toLocalFile())) || url.scheme() == QLatin1String("ssh")) {
            if (Document *const document{open(url)}; document != nullptr) {
                opened.append(QVariant::fromValue(document));
            }
        }
    }
    return opened;
}

Document *OpenDocuments::create()
{
    return adopt(Pointer{std::make_unique<Document>().release()});
}

Document *OpenDocuments::adopt(Pointer document)
{
    Document *const adopted{document.get()};
    QQmlEngine::setObjectOwnership(adopted, QQmlEngine::CppOwnership);
    disconnect(adopted, nullptr, this, nullptr);
    connect(adopted, &Document::errorOccurred, this, &OpenDocuments::errorOccurred);
    connect(adopted, &Document::changedOnDisk, this, [this, adopted] { emit changedOnDisk(adopted); });
    connect(adopted, &Document::modifiedChanged, this, &OpenDocuments::anyModifiedChanged);
    // A large file that could not be read after all: it was never open.
    connect(adopted, &Document::loadFailed, this, [this, adopted] { close(adopted); });
    // Saving an untitled document names it: the others are numbered again.
    connect(adopted, &Document::fileUrlChanged, this, [this] {
        numberUntitled();
        emit documentsChanged();
    });
    m_documents.insert(m_documents.begin(), std::move(document));
    // Shown by a plugin, or a text as it was: nothing for linters and servers.
    if (adopted->viewer().isEmpty() && !adopted->textDocument()->readOnly()) {
        // Linted as it opens (once read) and as it is saved.
        connect(adopted, &Document::loadingChanged, this, [this, adopted] { lintOpened(adopted); });
        QTimer::singleShot(0, adopted, [this, adopted] { lintOpened(adopted); });
        connect(adopted, &Document::saved, this, [this, adopted] { m_linters.lintFile(pathOf(adopted)); });
        m_languageServers.add(adopted);
    }
    numberUntitled();
    emit documentsChanged();
    return adopted;
}

void OpenDocuments::numberUntitled()
{
    // Oldest first: a new untitled document gets the next number.
    qint32 number{0};
    for (const Pointer &document : std::ranges::reverse_view(m_documents)) {
        if (document->fileUrl().isEmpty()) {
            document->setUntitledNumber(++number);
        }
    }
}

void OpenDocuments::close(Document *document)
{
    const auto found{std::ranges::find(m_documents, document, &Pointer::get)};
    if (found == m_documents.end()) {
        return;
    }
    emit documentClosing(document);
    m_languageServers.remove(document);
    const Pointer closed{std::move(*found)};
    m_documents.erase(found);
    disconnect(closed.get(), nullptr, this, nullptr);
    numberUntitled();
    emit documentsChanged();
}

void OpenDocuments::touch(Document *document)
{
    const auto found{std::ranges::find(m_documents, document, &Pointer::get)};
    if (found == m_documents.end() || found == m_documents.begin()) {
        return;
    }
    std::ranges::rotate(m_documents.begin(), found, std::next(found));
    emit documentsChanged();
}

Document *OpenDocuments::other(const Document *document) const
{
    const auto found{std::ranges::find_if(m_documents, [document](const Pointer &candidate) {
        return candidate.get() != document;
    })};
    return found != m_documents.end() ? found->get() : nullptr;
}

QVariantList OpenDocuments::documentsIn(const QList<QUrl> &urls) const
{
    // By path on the same machine (this Mac, or one host).
    const auto in{[](const QUrl &file, const QUrl &url) {
        const QString root{url.path()};
        if (root.isEmpty() || file.isEmpty() || file.scheme() != url.scheme() || file.authority() != url.authority()) {
            return false;
        }
        const QString path{file.path()};
        return path == root || path.startsWith(root + QLatin1Char('/'));
    }};
    std::vector<Document *> found;
    for (const Pointer &document : m_documents) {
        const QUrl file{document->fileUrl()};
        if (std::ranges::any_of(urls, [&](const QUrl &url) { return in(file, url); })) {
            found.emplace_back(document.get());
        }
    }
    return toList(found);
}

bool OpenDocuments::anyModified() const
{
    return std::ranges::any_of(m_documents, [](const Pointer &document) { return document->modified(); });
}

QVariantList OpenDocuments::modifiedDocuments() const
{
    std::vector<Document *> modified;
    for (const Pointer &document : m_documents) {
        if (document->modified()) {
            modified.emplace_back(document.get());
        }
    }
    return toList(modified);
}

void OpenDocuments::formatOnDisk(const QString &file, const QList<TextDocument::Lines> &lines)
{
    Pointer document{std::make_unique<Document>().release()};
    Document *const loaded{document.get()};
    connect(loaded, &Document::saved, this, [this, loaded] { doneFormatting(loaded); });
    connect(loaded, &Document::saveFailed, this, [this, loaded] { doneFormatting(loaded); });
    m_formatting.push_back(std::move(document));
    // A large file (read in the background) is left as written.
    if (!loaded->load(QUrl::fromLocalFile(file)) || loaded->loading() || !m_formatters.formatFixed(*loaded, lines)) {
        doneFormatting(loaded);
    }
}

void OpenDocuments::doneFormatting(const Document *document)
{
    std::erase_if(m_formatting, [document](const Pointer &each) { return each.get() == document; });
}

} // namespace kode
