#include "Workspace.h"

#include "Host.h"

#include <QHash>
#include <QJSEngine>
#include <QPointer>

namespace kode::sdk
{

class WorkspacePrivate
{
public:
    explicit WorkspacePrivate(Host &host) : host{&host} {}

    [[nodiscard]] DocumentRef *find(quint64 id) const { return documents.value(id).data(); }

    // The host owns the Workspace: it outlives it.
    QPointer<Host> host;
    // Children of the Workspace, by id.
    QHash<quint64, QPointer<DocumentRef>> documents;
};

Workspace::Workspace(Host &host) : d{std::make_unique<WorkspacePrivate>(host)}
{
    // The host is still being made: nothing of it is asked here.
    connect(&host, &Host::documentOpened, this, [this](quint64 id) {
        if (d->documents.contains(id)) {
            return;
        }
        auto *const document{std::make_unique<DocumentRef>(*d->host, id, this).release()};
        d->documents.insert(id, document);
        emit documentsChanged();
        emit documentOpened(document);
    });
    connect(&host, &Host::documentClosed, this, [this](quint64 id) {
        DocumentRef *const document{d->documents.take(id).data()};
        if (document == nullptr) {
            return;
        }
        emit document->closed();
        emit documentClosed(document);
        emit documentsChanged();
        document->deleteLater();
    });
    connect(&host, &Host::documentEdited, this, [this](quint64 id) {
        if (DocumentRef *const document{d->find(id)}; document != nullptr) {
            document->noteEdited();
        }
    });
    connect(&host, &Host::documentStateChanged, this, [this](quint64 id) {
        if (DocumentRef *const document{d->find(id)}; document != nullptr) {
            document->noteStateChanged();
        }
    });
    connect(&host, &Host::documentProblemsChanged, this, [this](quint64 id) {
        if (DocumentRef *const document{d->find(id)}; document != nullptr) {
            emit document->problemsChanged();
        }
    });
    connect(&host, &Host::documentSaved, this, [this](quint64 id) {
        if (DocumentRef *const document{d->find(id)}; document != nullptr) {
            emit document->saved();
            emit documentSaved(document);
        }
    });
    connect(&host, &Host::documentActionTriggered, this, [this](quint64 id, qint64 line, const QString &key) {
        if (DocumentRef *const document{d->find(id)}; document != nullptr) {
            emit document->actionTriggered(line, key);
        }
    });
    connect(&host, &Host::activeDocumentChanged, this, &Workspace::activeDocumentChanged);
    connect(&host, &Host::activeViewChanged, this, &Workspace::activeViewChanged);
    connect(&host, &Host::activeFolderChanged, this, &Workspace::folderChanged);
    connect(&host, &Host::folderClosed, this, &Workspace::folderClosed);
    connect(&host, &Host::mergeCompleted, this, &Workspace::mergeCompleted);
    connect(&host, &Host::reviewCompleted, this, &Workspace::reviewCompleted);
    connect(&host, &Host::notificationActivated, this, &Workspace::notificationActivated);
    connect(&host, &Host::buildFolderChanged, this, &Workspace::buildFolderChanged);
    connect(&host, &Host::editorFontChanged, this, &Workspace::editorFontChanged);
}

Workspace::~Workspace() = default;

Workspace *Workspace::shared() noexcept
{
    const Host *const host{Host::instance()};
    return host != nullptr ? &host->workspace() : nullptr;
}

Workspace *Workspace::create(QQmlEngine * /*engine*/, QJSEngine * /*scriptEngine*/)
{
    Workspace *const workspace{shared()};
    if (workspace != nullptr) {
        QJSEngine::setObjectOwnership(workspace, QJSEngine::CppOwnership);
    }
    return workspace;
}

QList<DocumentRef *> Workspace::documents() const
{
    QList<DocumentRef *> documents;
    for (const quint64 id : d->host->documents()) {
        if (DocumentRef *const document{d->find(id)}; document != nullptr) {
            documents.emplace_back(document);
        }
    }
    return documents;
}

DocumentRef *Workspace::activeDocument() const
{
    return d->find(d->host->activeDocument());
}

ViewRef *Workspace::activeView() const
{
    return d->host->activeView();
}

QUrl Workspace::folder() const
{
    return d->host->activeFolder();
}

QString Workspace::editorFontFamily() const
{
    return d->host->editorFontFamily();
}

qint32 Workspace::editorFontSize() const
{
    return d->host->editorFontSize();
}

QString Workspace::shellCommand(const QUrl &folder) const
{
    return d->host->shellCommand(folder);
}

bool Workspace::runCommand(const QString &command, const QUrl &target)
{
    return d->host->runCommand(command, target);
}

DocumentRef *Workspace::document(const QUrl &file) const
{
    const auto found{std::ranges::find_if(d->documents, [&file](const QPointer<DocumentRef> &document) {
        return document != nullptr && document->url() == file;
    })};
    return found != d->documents.end() ? found->data() : nullptr;
}

DocumentRef *Workspace::documentWithId(quint64 id) const
{
    return d->find(id);
}

void Workspace::open(const QUrl &file, qint32 line, qint32 column)
{
    d->host->open(file, line, column);
}

void Workspace::preview(const QUrl &file, qint32 line)
{
    d->host->preview(file, line);
}

void Workspace::openFolder(const QUrl &folder, bool here)
{
    d->host->openFolder(folder, here);
}

void Workspace::closeFolder(const QUrl &folder)
{
    d->host->closeFolder(folder);
}

void Workspace::followMove(const QUrl &from, const QUrl &to)
{
    d->host->followMove(from, to);
}

void Workspace::setBuildFolder(const QUrl &folder, const QUrl &build)
{
    d->host->setBuildFolder(folder, build);
}

void Workspace::setToolCommand(const QUrl &folder, const QStringList &prefix)
{
    d->host->setToolCommand(folder, prefix);
}

QUrl Workspace::buildFolder(const QUrl &folder) const
{
    return d->host->buildFolder(folder);
}

void Workspace::compare(const QUrl &file, const QString &before, const QString &after, const QStringList &titles)
{
    d->host->compare(file, before, after, titles);
}

void Workspace::review(const QUrl &file, const QString &before, const QString &after, const QStringList &titles)
{
    d->host->review(file, before, after, titles);
}

void Workspace::notify(const QString &title, const QString &body, const QString &tag)
{
    d->host->notify(title, body, tag);
}

void Workspace::openNew(const QString &text, const QString &syntax)
{
    d->host->openNew(text, syntax);
}

void Workspace::openText(const QUrl &file, const QString &text, const QString &title)
{
    d->host->openText(file, text, title);
}

void Workspace::merge(const QUrl &file, const QString &text)
{
    d->host->merge(file, text);
}

} // namespace kode::sdk
