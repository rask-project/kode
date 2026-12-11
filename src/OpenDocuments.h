#pragma once

#include "Document.h"
#include "Formatters.h"
#include "LanguageServers.h"
#include "Linters.h"

#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <memory>
#include <vector>

namespace kode
{

// Every document open in the app, as in Qt Creator: any split of any window
// shows one of them, and several may show the same one. Owns the
// Documents; the most recently shown comes first.
class OpenDocuments : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Most recently shown first.
    Q_PROPERTY(QVariantList documents READ documents NOTIFY documentsChanged)
    // By name, for the documents menu.
    Q_PROPERTY(QVariantList sortedDocuments READ sortedDocuments NOTIFY documentsChanged)
    Q_PROPERTY(qint32 count READ count NOTIFY documentsChanged)
    // Some document has unsaved changes (File > Save All).
    Q_PROPERTY(bool anyModified READ anyModified NOTIFY anyModifiedChanged)
    // Their language servers: the settings and what was found.
    Q_PROPERTY(kode::lsp::LanguageServers *languageServers READ languageServers CONSTANT)
    // Their formatters: what was found, and formatting one.
    Q_PROPERTY(kode::format::Formatters *formatters READ formatters CONSTANT)
    Q_PROPERTY(kode::lint::Linters *linters READ linters CONSTANT)
public:
    explicit OpenDocuments(QObject *parent = nullptr);
    ~OpenDocuments() override;

    [[nodiscard]] QVariantList documents() const;
    [[nodiscard]] QVariantList sortedDocuments() const;
    [[nodiscard]] qint32 count() const noexcept { return static_cast<qint32>(m_documents.size()); }

    // The document of `file`, read now if it is not open yet; null (and
    // errorOccurred()) when it cannot be read. A `kode:///path` URL (the
    // `kode` command) may name a file that does not exist yet: it opens
    // empty, and saving writes it.
    Q_INVOKABLE kode::Document *open(const QUrl &file);
    // Which plugin's viewer shows a file ("plugin/Component"; empty: none): asked before reading it as text;
    // which one previews a text file (Document::preview).
    void setViewers(std::function<QString(const QUrl &)> viewerFor, std::function<QString(const QUrl &)> previewFor)
    {
        m_viewerFor = std::move(viewerFor);
        m_previewFor = std::move(previewFor);
    }
    // The comparison of `file`'s `before` and `after` (`titles`: each side's;
    // docs/GIT.md, "Diffs"): one per file and titles, its texts replaced when
    // asked again.
    kode::Document *compare(const QUrl &file, const QString &before, const QString &after, const QStringList &titles);
    // The same to review, change by change (Comparison::review()): one per file and titles.
    kode::Document *review(const QUrl &file, const QString &before, const QString &after, const QStringList &titles);
    // `file`'s conflicts (`text`, with markers) in the merge editor; again while open: the same, as it is.
    kode::Document *merge(const QUrl &file, const QString &text);
    // `file`'s `text` as it was (`title`: the revision), read-only; again: the same document.
    kode::Document *showText(const QUrl &file, const QString &text, const QString &title);
    // Opens each of `files` still there, silently (a restored session); those opened, in order.
    Q_INVOKABLE QVariantList restore(const QStringList &files);
    // The open document of `file`, or null.
    Q_INVOKABLE [[nodiscard]] kode::Document *find(const QUrl &file) const;
    // A new, untitled document.
    Q_INVOKABLE kode::Document *create();
    // Removes `document` (deleted on the next event loop turn).
    Q_INVOKABLE void close(kode::Document *document);
    // `document` was shown: it moves to the front.
    Q_INVOKABLE void touch(kode::Document *document);
    // The most recent document other than `document`, or null.
    Q_INVOKABLE [[nodiscard]] kode::Document *other(const kode::Document *document) const;
    Q_INVOKABLE [[nodiscard]] QVariantList modifiedDocuments() const;
    [[nodiscard]] bool anyModified() const;
    // The documents of `urls`, or of files in those that are folders.
    Q_INVOKABLE [[nodiscard]] QVariantList documentsIn(const QList<QUrl> &urls) const;
    // `from` (a file or folder) was renamed or moved to `to`: the documents of it, or in it, follow.
    Q_INVOKABLE void fileMoved(const QUrl &from, const QUrl &to);
    // `url` is a folder on disk (a window's folder, not a document).
    Q_INVOKABLE [[nodiscard]] bool isFolder(const QUrl &url) const;
    // On a host (ssh://).
    Q_INVOKABLE [[nodiscard]] static bool isRemote(const QUrl &url);
    // How a folder is kept in Open Recent: a host's with a trailing slash (isFolder() tells it then).
    Q_INVOKABLE [[nodiscard]] static QUrl recentFolder(const QUrl &folder);
    // The file's or folder's name ("/" for a host's root).
    Q_INVOKABLE [[nodiscard]] static QString entryName(const QUrl &url);
    // A recent entry's name for the menu: the file's or folder's, and a host's after it.
    Q_INVOKABLE [[nodiscard]] static QString recentName(const QUrl &url);
    // Where a recent entry is, for the start page: "~/src/app", or "me@box:/srv/app" on a host.
    Q_INVOKABLE [[nodiscard]] static QString recentLocation(const QUrl &url);
    [[nodiscard]] lsp::LanguageServers *languageServers() noexcept { return &m_languageServers; }
    [[nodiscard]] format::Formatters *formatters() noexcept { return &m_formatters; }
    [[nodiscard]] lint::Linters *linters() noexcept { return &m_linters; }
    // The texts of the documents open on files under `folder`, by path (those still loading aside).
    [[nodiscard]] QHash<QString, QString> textsUnder(const QString &folder) const;
    // Where the symbol at `position` of `document` is defined: the language
    // server answers with locationsFound(ticket); 0: none to ask.
    Q_INVOKABLE qint32 findDefinition(kode::Document *document, qint64 position);
    // Where the symbol at `position` of `document` is used: referencesFound(ticket); 0: none to ask.
    Q_INVOKABLE qint32 findReferences(kode::Document *document, qint64 position);
    // The header of a source file or its source: locationsFound(ticket).
    Q_INVOKABLE qint32 switchHeaderSource(kode::Document *document);
    // The quick fixes and refactorings for [start, end) of `document`:
    // codeActionsFound(ticket) with their titles; applyCodeAction() makes one.
    Q_INVOKABLE qint32 requestCodeActions(kode::Document *document, qint64 start, qint64 end);
    Q_INVOKABLE void applyCodeAction(qint32 ticket, qint32 index);
    // `folder` without a trailing slash, links resolved, to compare, name and key it.
    Q_INVOKABLE [[nodiscard]] static QUrl cleanFolder(const QUrl &folder);
    // A link's `target` (a presented Markdown link) from a document at `from`: a
    // file to open here (relative to it; ssh:// on its host), else empty
    // (a web address: the system opens it).
    Q_INVOKABLE [[nodiscard]] static QUrl linkedFile(const QUrl &from, const QString &target);

signals:
    void documentsChanged();
    void anyModifiedChanged();
    // Views showing `document` must show another one.
    void documentClosing(kode::Document *document);
    void errorOccurred(const QString &message);
    // Another program changed `document`'s file while it has unsaved changes.
    void changedOnDisk(kode::Document *document);
    // Each {file, line, column, label}; line -1: the file only.
    void locationsFound(qint32 ticket, const QVariantList &locations);
    // Each {file, line, column, length, label}.
    void referencesFound(qint32 ticket, const QVariantList &locations);
    void codeActionsFound(qint32 ticket, const QStringList &titles);

private:
    // A local document's path as the file system has it; empty for others.
    [[nodiscard]] static QString pathOf(const Document *document);
    // The linter's findings for its file, while they match its text.
    void showFindings(Document *document) const;
    void lintOpened(Document *document);
    // clang-tidy's fixes made in `file`, not open, formatted on `lines`.
    void formatOnDisk(const QString &file, const QList<TextDocument::Lines> &lines);
    void doneFormatting(const Document *document);

    struct DeleteLater {
        void operator()(QObject *object) const { object->deleteLater(); }
    };
    using Pointer = std::unique_ptr<Document, DeleteLater>;

    Document *adopt(Pointer document);
    void numberUntitled();

    // Most recently shown first. std::vector: QList needs copyable elements.
    std::vector<Pointer> m_documents;
    // Files not open whose fixed lines are formatted: loaded, formatted, saved, gone.
    std::vector<Pointer> m_formatting;
    std::function<QString(const QUrl &)> m_viewerFor;
    std::function<QString(const QUrl &)> m_previewFor;
    lsp::LanguageServers m_languageServers;
    format::Formatters m_formatters{m_languageServers};
    lint::Linters m_linters{m_languageServers};
};

} // namespace kode
