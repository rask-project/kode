#include "FileTree.h"

#include "FileKinds.h"
#include "FileOperations.h"
#include "remote/Hosts.h"
#include "remote/Ssh.h"

#include <algorithm>
#include <iterator>
#include <ranges>

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QMetaObject>
#include <QMimeData>
#include <QPointer>
#include <QProcess>

namespace kode
{

namespace
{

// The folder that holds `path` on a host ("/" for one at the top).
QString parentOf(const QString &path)
{
    const qsizetype slash{path.lastIndexOf(u'/')};
    return slash <= 0 ? QStringLiteral("/") : path.left(slash);
}

QString childOf(const QString &folder, const QString &name)
{
    return (folder == QLatin1String("/") ? QString{} : folder) + u'/' + name;
}

QUrl withPath(QUrl url, const QString &path)
{
    url.setPath(path);
    return url;
}

} // namespace

QIcon NoFileIcons::icon(IconType type) const
{
    Q_UNUSED(type)
    return {};
}

QIcon NoFileIcons::icon(const QFileInfo &info) const
{
    Q_UNUSED(info)
    return {};
}

// Not empty: QFileSystemModel shows an entry once its information differs from what it had.
QString NoFileIcons::type(const QFileInfo &info) const
{
    return info.isDir() ? QStringLiteral("Folder") : QStringLiteral("File");
}

FileTree::FileTree(QObject *parent) : QSortFilterProxyModel(parent)
{
    m_files.setIconProvider(&m_noIcons);
    m_collator.setNumericMode(true);
    m_collator.setCaseSensitivity(Qt::CaseInsensitive);
    m_files.setReadOnly(true);
    m_files.setFilter(QDir::AllEntries | QDir::AllDirs | QDir::NoDotAndDotDot);
    setSourceModel(&m_files);
    setDynamicSortFilter(true);
    sort(0);
    connect(&m_files, &QFileSystemModel::directoryLoaded, this, [this](const QString &path) {
        emit folderLoaded(QUrl::fromLocalFile(path));
    });
    connect(&m_remote, &remote::RemoteTree::folderLoaded, this, [this](const QString &path) {
        if (m_remote.host() != nullptr) {
            emit folderLoaded(m_remote.host()->fileUrl(path));
        }
    });
}

FileTree::~FileTree()
{
    setSourceModel(nullptr);
}

void FileTree::setFolder(const QUrl &url)
{
    // Without a trailing slash (the Finder sends one): paths below it are compared.
    QUrl folder;
    if (url.isLocalFile()) {
        folder = QUrl::fromLocalFile(QDir::cleanPath(url.toLocalFile()));
    } else if (!remote::ssh::destinationOf(url).isEmpty()) {
        folder = remote::ssh::fileUrl(remote::ssh::destinationOf(url), QDir::cleanPath(url.path()));
    }
    if (folder == m_folder) {
        return;
    }
    m_folder = folder;
    m_selected.clear();
    m_anchor.clear();
    emit selectionChanged();
    if (remote()) {
        m_files.setRootPath({});
        m_remote.setShowHidden(showHidden());
        m_remote.setRoot(remote::Hosts::shared().forUrl(folder), folder.path());
        if (sourceModel() != &m_remote) {
            setSourceModel(&m_remote);
        }
    } else {
        m_remote.setRoot(nullptr, {});
        if (sourceModel() != &m_files) {
            setSourceModel(&m_files);
        }
        beginFilterChange();
        m_files.setRootPath(folder.toLocalFile());
        m_chain.clear();
        for (QModelIndex index{m_files.index(folder.toLocalFile())}; index.isValid(); index = index.parent()) {
            m_chain.emplace_back(index);
        }
        endFilterChange(Direction::Rows);
    }
    emit folderChanged();
    emit rootIndexChanged();
}

void FileTree::setPackages(const QStringList &packages)
{
    if (m_packages == packages) {
        return;
    }
    beginResetModel();
    m_packages = packages;
    endResetModel();
    emit packagesChanged();
    emit rootIndexChanged();
}

bool FileTree::isPackage(const QString &name) const
{
    return name.contains(u'.') && m_packages.contains(name.section(u'.', -1), Qt::CaseInsensitive);
}

void FileTree::setShowHidden(bool show)
{
    if (show == showHidden()) {
        return;
    }
    m_files.setFilter(m_files.filter() ^ QDir::Hidden);
    m_remote.setShowHidden(show);
    emit showHiddenChanged();
    emit rootIndexChanged();
}

QUrl FileTree::parentFolder() const
{
    if (remote()) {
        return m_folder.path() == QLatin1String("/") ? QUrl{} : withPath(m_folder, parentOf(m_folder.path()));
    }
    const QString folder{m_folder.toLocalFile()};
    if (folder.isEmpty() || QDir{folder}.isRoot()) {
        return {};
    }
    return QUrl::fromLocalFile(QFileInfo{folder}.absolutePath());
}

bool FileTree::showHidden() const
{
    return m_files.filter().testFlag(QDir::Hidden);
}

QModelIndex FileTree::rootIndex() const
{
    // A host's folder is the remote tree's top.
    if (!m_folder.isLocalFile()) {
        return {};
    }
    return mapFromSource(m_files.index(m_folder.toLocalFile()));
}

bool FileTree::contains(const QUrl &file) const
{
    if (remote()) {
        const QString root{m_folder.path() == QLatin1String("/") ? QString{} : m_folder.path()};
        return remote::ssh::destinationOf(file) == remote::ssh::destinationOf(m_folder) &&
               file.path().startsWith(root + u'/') && file.path().size() > root.size() + 1;
    }
    const QString folder{m_folder.toLocalFile()};
    return !folder.isEmpty() && file.toLocalFile().startsWith(folder + QLatin1Char('/'));
}

QModelIndex FileTree::indexOf(const QUrl &file)
{
    return listedIndex(file, true);
}

QModelIndex FileTree::listedIndex(const QUrl &url, bool read)
{
    if (!contains(url)) {
        return {};
    }
    if (remote()) {
        return mapFromSource(m_remote.indexOf(url.path()));
    }
    // Down the rows listed, never QFileSystemModel::index(path): it shows what it has not listed at once, in the
    // middle of whatever the view is doing (a drop), and the TreeView's rows go astray. A folder not read yet is read
    // in the background, its entries arriving as rows (FileTree::folderLoaded).
    QModelIndex index{m_files.index(m_folder.toLocalFile())};
    const QString relative{QDir{m_folder.toLocalFile()}.relativeFilePath(url.toLocalFile())};
    for (const QString &name : relative.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (read && m_files.canFetchMore(index)) {
            m_files.fetchMore(index);
        }
        const auto rows{std::views::iota(0, m_files.rowCount(index))};
        const auto row{std::ranges::find_if(rows, [&](qint32 row) {
            return m_files.fileName(m_files.index(row, 0, index)) == name;
        })};
        if (row == rows.end()) {
            return {};
        }
        index = m_files.index(*row, 0, index);
    }
    return mapFromSource(index);
}

void FileTree::setSelection(QList<QUrl> urls)
{
    QList<QUrl> changed;
    std::ranges::copy_if(m_selected, std::back_inserter(changed), [&urls](const QUrl &url) {
        return !urls.contains(url);
    });
    std::ranges::copy_if(urls, std::back_inserter(changed), [this](const QUrl &url) {
        return !m_selected.contains(url);
    });
    const QUrl last{selected()};
    m_selected = std::move(urls);
    for (const QUrl &url : std::as_const(changed)) {
        if (const QModelIndex index{listedIndex(url, false)}; index.isValid()) {
            emit dataChanged(index, index, {SelectedRole});
        }
    }
    if (!changed.isEmpty() || last != selected()) {
        emit selectionChanged();
    }
}

bool FileTree::isSelectedAt(const QModelIndex &index) const
{
    return index.isValid() && m_selected.contains(urlAt(mapToSource(index)));
}

void FileTree::select(const QUrl &url)
{
    m_anchor = url;
    setSelection(url.isEmpty() ? QList<QUrl>{} : QList<QUrl>{url});
}

void FileTree::toggleSelected(const QUrl &url)
{
    m_anchor = url;
    QList<QUrl> urls{m_selected};
    if (urls.removeAll(url) == 0) {
        urls.append(url);
    }
    setSelection(std::move(urls));
}

namespace
{

// The TreeView's row of `index`, by its QML methods (TreeView has no public C++ API); -1: not shown.
qint32 rowOf(QObject *view, const QModelIndex &index)
{
    qint32 row{-1};
    if (index.isValid()) {
        QMetaObject::invokeMethod(view, "rowAtIndex", Q_RETURN_ARG(qint32, row), Q_ARG(QModelIndex, index));
    }
    return row;
}

QUrl urlOfRow(QObject *view, qint32 row)
{
    QModelIndex index;
    QMetaObject::invokeMethod(view, "index", Q_RETURN_ARG(QModelIndex, index), Q_ARG(qint32, row), Q_ARG(qint32, 0));
    return index.data(FileTree::FileUrlRole).toUrl();
}

QList<QUrl> urlsOfRows(QObject *view, qint32 first, qint32 last)
{
    QList<QUrl> urls;
    for (qint32 row{std::min(first, last)}; row <= std::max(first, last); ++row) {
        if (QUrl url{urlOfRow(view, row)}; !url.isEmpty()) {
            urls.emplace_back(std::move(url));
        }
    }
    return urls;
}

} // namespace

void FileTree::selectThrough(QObject *view, const QUrl &url)
{
    const qint32 from{rowOf(view, listedIndex(m_anchor, false))};
    const qint32 to{rowOf(view, listedIndex(url, false))};
    if (view == nullptr || from < 0 || to < 0) {
        select(url);
        return;
    }
    QList<QUrl> urls{urlsOfRows(view, from, to)};
    // The one clicked is the one chosen last.
    urls.removeAll(url);
    urls.append(url);
    setSelection(std::move(urls));
}

void FileTree::selectRows(QObject *view, qint32 first, qint32 last)
{
    const qint32 rows{view == nullptr ? 0 : view->property("rows").value<qint32>()};
    const qint32 low{std::max(std::min(first, last), 0)};
    const qint32 high{std::min(std::max(first, last), rows - 1)};
    if (low > high) {
        select({});
        return;
    }
    QList<QUrl> urls{urlsOfRows(view, low, high)};
    m_anchor = urls.constFirst();
    setSelection(std::move(urls));
}

bool FileTree::isFolder(const QUrl &url) const
{
    if (isPackage(url.fileName())) {
        return false;
    }
    return remote() ? m_remote.knowsFolder(url.path()) : QFileInfo{url.toLocalFile()}.isDir();
}

QUrl FileTree::folderFor(const QUrl &url) const
{
    if (remote()) {
        return m_remote.knowsFolder(url.path()) ? url : withPath(url, parentOf(url.path()));
    }
    const QFileInfo info{url.toLocalFile()};
    return QUrl::fromLocalFile(info.isDir() ? info.absoluteFilePath() : info.absolutePath());
}

namespace
{

// The URL of `made`, or an empty one after reporting its error through `report`.
template <typename Report> QUrl urlOf(const std::expected<QString, QString> &made, Report report)
{
    if (!made) {
        report(made.error());
        return {};
    }
    return QUrl::fromLocalFile(*made);
}

} // namespace

QUrl FileTree::createFile(const QUrl &folder)
{
    if (remote()) {
        return remoteCreate(folder, false);
    }
    return urlOf(files::createFile(folder.toLocalFile()), [this](const QString &error) { emit errorOccurred(error); });
}

QUrl FileTree::createFolder(const QUrl &folder)
{
    if (remote()) {
        return remoteCreate(folder, true);
    }
    return urlOf(files::createFolder(folder.toLocalFile()), [this](const QString &error) {
        emit errorOccurred(error);
    });
}

QUrl FileTree::rename(const QUrl &url, const QString &name)
{
    if (remote()) {
        return remoteRename(url, name);
    }
    const QUrl renamed{urlOf(files::rename(url.toLocalFile(), name), [this](const QString &error) {
        emit errorOccurred(error);
    })};
    if (!renamed.isEmpty() && renamed != url) {
        emit moved(url, renamed);
    }
    return renamed;
}

QUrl FileTree::duplicate(const QUrl &url)
{
    if (remote()) {
        return remoteCopy(url, folderFor(url).path(), false);
    }
    const QString path{url.toLocalFile()};
    return urlOf(files::copyInto(path, QFileInfo{path}.absolutePath()), [this](const QString &error) {
        emit errorOccurred(error);
    });
}

QUrl FileTree::copyInto(const QUrl &url, const QUrl &folder)
{
    if (remote()) {
        if (remote::ssh::destinationOf(url) != remote::ssh::destinationOf(m_folder)) {
            emit errorOccurred(tr("“%1” is not on this host: it can only be dropped where it is.").arg(url.fileName()));
            return {};
        }
        return remoteCopy(url, folder.path(), false);
    }
    if (!url.isLocalFile()) {
        return {};
    }
    const QString path{url.toLocalFile()};
    return urlOf(files::copyInto(path, folder.toLocalFile()), [this](const QString &error) {
        emit errorOccurred(error);
    });
}

QUrl FileTree::moveInto(const QUrl &url, const QUrl &folder)
{
    if (remote()) {
        if (remote::ssh::destinationOf(url) != remote::ssh::destinationOf(m_folder)) {
            emit errorOccurred(tr("“%1” is not on this host: it can only be dropped where it is.").arg(url.fileName()));
            return {};
        }
        return remoteCopy(url, folder.path(), true);
    }
    if (!url.isLocalFile()) {
        return {};
    }
    const QString path{url.toLocalFile()};
    const QUrl made{urlOf(files::moveInto(path, folder.toLocalFile()), [this](const QString &error) {
        emit errorOccurred(error);
    })};
    if (!made.isEmpty() && made != url) {
        emit moved(url, made);
    }
    return made;
}

bool FileTree::moveToTrash(const QUrl &url)
{
    if (remote()) {
        const QString folder{folderFor(url).path()};
        m_remote.remove(url.path());
        ask(QStringLiteral("fs/trash"), {{QStringLiteral("path"), url.path()}}, folder);
        return true;
    }
    if (const std::expected<void, QString> trashed{files::moveToTrash(url.toLocalFile())}; !trashed) {
        emit errorOccurred(trashed.error());
        return false;
    }
    return true;
}

QUrl FileTree::duplicateAll(const QList<QUrl> &urls)
{
    QUrl last;
    for (const QUrl &url : urls) {
        const QUrl made{duplicate(url)};
        last = made.isEmpty() ? last : made;
    }
    return last;
}

bool FileTree::trashAll(const QList<QUrl> &urls)
{
    QList<QUrl> kept{m_selected};
    bool any{false};
    for (const QUrl &url : urls) {
        if (moveToTrash(url)) {
            any = true;
            kept.removeAll(url);
        }
    }
    setSelection(std::move(kept));
    return any;
}

QUrl FileTree::copyAllInto(const QList<QUrl> &urls, const QUrl &folder)
{
    QUrl last;
    for (const QUrl &url : urls) {
        const QUrl made{copyInto(url, folder)};
        last = made.isEmpty() ? last : made;
    }
    return last;
}

QUrl FileTree::moveAllInto(const QList<QUrl> &urls, const QUrl &folder)
{
    QUrl last;
    for (const QUrl &url : urls) {
        const QUrl made{moveInto(url, folder)};
        last = made.isEmpty() ? last : made;
    }
    return last;
}

void FileTree::copy(const QList<QUrl> &urls, bool cut)
{
    QStringList texts;
    texts.reserve(urls.size());
    std::ranges::transform(urls, std::back_inserter(texts), [](const QUrl &url) {
        return url.isLocalFile() ? url.toLocalFile() : url.toString();
    });
    auto mime{std::make_unique<QMimeData>()};
    mime->setUrls(urls);
    mime->setText(texts.join(u'\n'));
    // The clipboard owns the data.
    QGuiApplication::clipboard()->setMimeData(mime.release());
    m_cut = cut ? urls : QList<QUrl>{};
}

bool FileTree::canPaste()
{
    const QMimeData *const mime{QGuiApplication::clipboard()->mimeData()};
    return mime != nullptr && std::ranges::any_of(mime->urls(), [](const QUrl &url) {
               return url.isLocalFile() || url.scheme() == QLatin1String("ssh");
           });
}

QUrl FileTree::paste(const QUrl &folder)
{
    const QMimeData *const mime{QGuiApplication::clipboard()->mimeData()};
    if (mime == nullptr) {
        return {};
    }
    const QList<QUrl> urls{mime->urls()};
    const bool cut{!m_cut.isEmpty() && urls == m_cut};
    const auto report{[this](const QString &error) { emit errorOccurred(error); }};
    QUrl last;
    for (const QUrl &url : urls) {
        if (remote()) {
            // Only within the host: nothing crosses between machines here.
            if (remote::ssh::destinationOf(url) != remote::ssh::destinationOf(m_folder)) {
                report(tr("“%1” is not on this host: it can only be pasted where it is.").arg(url.fileName()));
                continue;
            }
            const QUrl pasted{remoteCopy(url, folder.path(), cut)};
            last = pasted.isEmpty() ? last : pasted;
            continue;
        }
        if (!url.isLocalFile()) {
            continue;
        }
        const QString path{url.toLocalFile()};
        const QUrl pasted{
            cut ? urlOf(files::moveInto(path, folder.toLocalFile()), report)
                : urlOf(files::copyInto(path, folder.toLocalFile()), report)
        };
        if (pasted.isEmpty()) {
            continue;
        }
        if (cut && pasted != url) {
            emit moved(url, pasted);
        }
        last = pasted;
    }
    if (cut) {
        m_cut.clear();
        QGuiApplication::clipboard()->clear();
    }
    return last;
}

void FileTree::copyPath(const QList<QUrl> &urls)
{
    QStringList paths;
    paths.reserve(urls.size());
    std::ranges::transform(urls, std::back_inserter(paths), [](const QUrl &url) {
        return url.isLocalFile() ? url.toLocalFile() : url.path();
    });
    QGuiApplication::clipboard()->setText(paths.join(u'\n'));
}

void FileTree::revealInFinder(const QUrl &url)
{
    QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-R"), url.toLocalFile()});
}

QString FileTree::iconSource(const QString &path, bool folder)
{
    // By kind, never by the file: asking the system for a file's own icon reads it (a cloud folder's, slowly).
    if (folder) {
        return QStringLiteral("image://fileicon/:folder");
    }
    const QString name{path.sliced(path.lastIndexOf(u'/') + 1)};
    if (const std::optional<FileKind> kind{fileKind(name)}) {
        return QStringLiteral("image://codeicon/") + kind->key;
    }
    const qsizetype dot{name.lastIndexOf(u'.')};
    return QStringLiteral("image://fileicon/:type/") +
           QString::fromLatin1(QUrl::toPercentEncoding(dot > 0 ? name.sliced(dot + 1).toLower() : QString{}));
}

QString FileTree::packageIconSource(const QString &path)
{
    return QStringLiteral("image://fileicon") + QString::fromLatin1(QUrl::toPercentEncoding(path, "/"));
}

bool FileTree::isFolderAt(const QModelIndex &source) const
{
    if (!(remote() ? m_remote.isFolder(source) : m_files.isDir(source))) {
        return false;
    }
    return !isPackage(nameAt(source));
}

QString FileTree::nameAt(const QModelIndex &source) const
{
    return remote() ? m_remote.name(source) : m_files.fileName(source);
}

QUrl FileTree::urlAt(const QModelIndex &source) const
{
    if (remote()) {
        return m_remote.host() != nullptr ? m_remote.host()->fileUrl(m_remote.path(source)) : QUrl{};
    }
    return QUrl::fromLocalFile(m_files.filePath(source));
}

bool FileTree::hasChildren(const QModelIndex &parent) const
{
    return (!parent.isValid() || isFolderAt(mapToSource(parent))) && QSortFilterProxyModel::hasChildren(parent);
}

QVariant FileTree::data(const QModelIndex &index, qint32 role) const
{
    switch (role) {
    case IconSourceRole: {
        const QModelIndex source{mapToSource(index)};
        if (!remote()) {
            const bool folder{m_files.isDir(source)};
            // A package (an app, an .icon) has an icon of its own.
            return folder && !isFolderAt(source) ? packageIconSource(m_files.filePath(source))
                                                 : iconSource(m_files.filePath(source), folder);
        }
        // Not on this Mac: by kind too.
        return iconSource(m_remote.name(source), m_remote.isFolder(source));
    }
    case IsFolderRole:
        return isFolderAt(mapToSource(index));
    case QFileSystemModel::FileNameRole:
        return nameAt(mapToSource(index));
    case FileUrlRole:
        return urlAt(mapToSource(index));
    case SelectedRole:
        return !m_selected.isEmpty() && m_selected.contains(urlAt(mapToSource(index)));
    default:
        return QSortFilterProxyModel::data(index, role);
    }
}

remote::Connection *FileTree::connection()
{
    remote::Host const *const host{m_remote.host()};
    remote::Connection *const connection{host != nullptr ? host->connection() : nullptr};
    if (connection == nullptr) {
        emit errorOccurred(tr("The host is not connected."));
    }
    return connection;
}

QString FileTree::remoteFreeName(const QString &folder, const QString &name, const QString &suffix) const
{
    const qsizetype dot{name.lastIndexOf(u'.')};
    const bool split{dot > 0 && !m_remote.knowsFolder(childOf(folder, name))};
    const QString base{split ? name.left(dot) : name};
    const QString extension{split ? name.mid(dot) : QString{}};
    QString candidate{suffix.isEmpty() ? name : base + suffix + extension};
    for (qint32 number{2}; m_remote.has(folder, candidate); ++number) {
        candidate = base + suffix + u' ' + QString::number(number) + extension;
    }
    return candidate;
}

void FileTree::ask(
    const QString &method,
    const QJsonObject &params,
    const QString &folder,
    const QUrl &from,
    const QUrl &to,
    bool relist
)
{
    remote::Connection *const link{connection()};
    if (link == nullptr) {
        m_remote.refresh(folder);
        return;
    }
    const QPointer<FileTree> self{this};
    // Not the bool itself: a lambda holding it is padded.
    const QString relisted{relist ? folder : QString{}};
    link->request(method, params, [self, folder, relisted, from, to](const remote::Connection::Result &result) {
        if (self == nullptr) {
            return;
        }
        if (!result) {
            emit self->errorOccurred(result.error().message);
            self->m_remote.refresh(folder);
            return;
        }
        if (!relisted.isEmpty()) {
            self->m_remote.refresh(relisted);
        }
        if (!from.isEmpty()) {
            emit self->moved(from, to);
        }
    });
}

QUrl FileTree::remoteCreate(const QUrl &folder, bool isFolder)
{
    const QString dir{folder.path()};
    if (m_remote.host() == nullptr || !m_remote.knowsFolder(dir)) {
        return {};
    }
    const QString name{remoteFreeName(dir, isFolder ? tr("untitled folder") : tr("untitled"))};
    const QString path{childOf(dir, name)};
    m_remote.insert(dir, name, isFolder);
    ask(QStringLiteral("fs/create"), {{QStringLiteral("path"), path}, {QStringLiteral("folder"), isFolder}}, dir);
    return m_remote.host()->fileUrl(path);
}

QUrl FileTree::remoteRename(const QUrl &url, const QString &name)
{
    const std::expected<QString, QString> typed{files::typedPath(name)};
    if (!typed) {
        emit errorOccurred(typed.error());
        return {};
    }
    const bool asFolder{typed->endsWith(u'/') && !m_remote.knowsFolder(url.path())};
    const QString relative{typed->endsWith(u'/') ? typed->chopped(1) : *typed};
    const QString parent{parentOf(url.path())};
    if (relative == url.fileName() && !asFolder) {
        return url;
    }
    // A path's first folder may be one there: the host tells whether its end is taken.
    if (!relative.contains(u'/') && m_remote.has(parent, relative)) {
        emit errorOccurred(tr("The name “%1” is already taken.").arg(relative));
        return {};
    }
    const QString to{childOf(parent, relative)};
    const QUrl renamed{m_remote.host()->fileUrl(to)};
    if (asFolder) {
        m_remote.remove(url.path());
        remoteFileIntoFolder(url.path(), to, parent);
        return renamed;
    }
    if (relative.contains(u'/')) {
        // Folders made on the way: listed once there.
        m_remote.remove(url.path());
    } else {
        m_remote.rename(url.path(), relative);
    }
    ask(QStringLiteral("fs/rename"),
        {{QStringLiteral("from"), url.path()}, {QStringLiteral("to"), to}},
        parent,
        url,
        renamed,
        relative.contains(u'/'));
    return renamed;
}

void FileTree::remoteFileIntoFolder(const QString &file, const QString &folder, const QString &parent)
{
    remote::Connection *const link{connection()};
    if (link == nullptr) {
        m_remote.refresh(parent);
        return;
    }
    const QPointer<FileTree> self{this};
    // Only an empty file (New File's): one with contents stays.
    link->request(
        QStringLiteral("fs/stat"),
        {{QStringLiteral("path"), file}},
        [self, file, folder, parent](const remote::Connection::Result &result) {
            if (self == nullptr) {
                return;
            }
            if (!result || result->toObject().value(QStringLiteral("size")).toInteger() != 0) {
                emit self->errorOccurred(
                    tr("“%1” is not empty: only an empty file becomes a folder.").arg(file.section(u'/', -1))
                );
                self->m_remote.refresh(parent);
                return;
            }
            self->ask(QStringLiteral("fs/remove"), {{QStringLiteral("path"), file}}, parent);
            self->ask(
                QStringLiteral("fs/create"),
                {{QStringLiteral("path"), folder}, {QStringLiteral("folder"), true}},
                parent,
                {},
                {},
                true
            );
        }
    );
}

QUrl FileTree::remoteCopy(const QUrl &url, const QString &folder, bool move)
{
    const QString parent{parentOf(url.path())};
    if (move && parent == folder) {
        return url;
    }
    const QString name{remoteFreeName(folder, url.fileName(), !move && parent == folder ? tr(" copy") : QString{})};
    const QString to{childOf(folder, name)};
    const QUrl made{m_remote.host()->fileUrl(to)};
    m_remote.insert(folder, name, m_remote.knowsFolder(url.path()));
    if (move) {
        m_remote.remove(url.path());
    }
    const QJsonObject params{{QStringLiteral("from"), url.path()}, {QStringLiteral("to"), to}};
    if (!move) {
        ask(QStringLiteral("fs/copy"), params, folder);
        return made;
    }
    // Moved: the documents of it follow.
    ask(QStringLiteral("fs/rename"), params, folder, url, made);
    return made;
}

QHash<qint32, QByteArray> FileTree::roleNames() const
{
    QHash<qint32, QByteArray> names{QSortFilterProxyModel::roleNames()};
    // Its own, not the source's: a host's tree has no QFileSystemModel roles.
    names.insert(QFileSystemModel::FileNameRole, QByteArrayLiteral("fileName"));
    names.insert(IconSourceRole, QByteArrayLiteral("iconSource"));
    names.insert(IsFolderRole, QByteArrayLiteral("isFolder"));
    names.insert(FileUrlRole, QByteArrayLiteral("fileUrl"));
    // Not "selected": TreeView sets a delegate's required `selected` from its selection model.
    names.insert(SelectedRole, QByteArrayLiteral("isSelected"));
    return names;
}

bool FileTree::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    const bool leftFolder{isFolderAt(left)};
    if (leftFolder != isFolderAt(right)) {
        return leftFolder;
    }
    return m_collator.compare(nameAt(left), nameAt(right)) < 0;
}

// Above the folder, only the folders down to it: the TreeView looks for the next sibling of a folder above its root
// when rows are added after an expanded folder at the end (QQmlTreeModelToTableModel::lastChildIndex()), and one
// there (the folder before Make Root, a folder beside it) has no row: the rows go in at -1 and its list is corrupt.
bool FileTree::filterAcceptsRow(qint32 sourceRow, const QModelIndex &sourceParent) const
{
    const auto inChain{[this](const QModelIndex &index) {
        return std::ranges::any_of(m_chain, [&index](const QPersistentModelIndex &link) { return link == index; });
    }};
    if (sourceModel() != &m_files ||
        (sourceParent.isValid() && (!inChain(sourceParent) || m_chain.first() == sourceParent))) {
        return true;
    }
    return inChain(m_files.index(sourceRow, 0, sourceParent));
}

bool FileTree::filterAcceptsColumn(qint32 column, const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return column == 0;
}

} // namespace kode
