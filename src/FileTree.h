#pragma once

#include "remote/RemoteTree.h"

#include <QAbstractFileIconProvider>
#include <QCollator>
#include <QFileSystemModel>
#include <QJsonObject>
#include <QList>
#include <QModelIndex>
#include <QSortFilterProxyModel>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

// What QFileSystemModel asks of each entry it lists, on the GUI thread too (fileSystemChanged()): no
// icon (the sidebar asks for them by type) and a type from what was read. Its default asks the system
// for each file's icon and reads its first bytes for its MIME type: in a cloud folder (Google Drive's),
// it downloads each file, and the window waits.
class NoFileIcons : public QAbstractFileIconProvider
{
public:
    [[nodiscard]] QIcon icon(IconType type) const override;
    [[nodiscard]] QIcon icon(const QFileInfo &info) const override;
    [[nodiscard]] QString type(const QFileInfo &info) const override;
};

// A folder's files for the sidebar's TreeView, as VS Code's explorer:
// folders first, then files, by name as the Finder sorts them (numbers by
// value). QFileSystemModel reads the folders in its own thread as they are
// expanded and follows changes on disk; this keeps the name column only.
// Also what the sidebar's menu does to files (FileOperations): each reports
// a failure with errorOccurred(), and a move or rename with moved() (open
// documents follow their file). An ssh:// folder is on a host (a
// RemoteTree instead of QFileSystemModel): its operations show at once,
// the names chosen from the folder's listing, and are made there next; one
// that fails reports it and lists the folder again.
class FileTree : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY folderChanged)
    // The folder that holds it; none at the top of the disk.
    Q_PROPERTY(QUrl parentFolder READ parentFolder NOTIFY folderChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    // The folder's index, for TreeView.rootIndex; invalid without a folder.
    Q_PROPERTY(QModelIndex rootIndex READ rootIndex NOTIFY rootIndexChanged)
    // The folder is on a host (no Finder there).
    Q_PROPERTY(bool remote READ remote NOTIFY folderChanged)
    // Extensions of packages shown as files, as the Finder does (those a plugin's viewer shows: an .icon).
    Q_PROPERTY(QStringList packages READ packages WRITE setPackages NOTIFY packagesChanged)
    // The entries selected, in the order chosen (SelectedRole tells each row).
    Q_PROPERTY(QList<QUrl> selection READ selection NOTIFY selectionChanged)
    // The one chosen last: what one-entry actions (open, rename) act on; empty: none.
    Q_PROPERTY(QUrl selected READ selected NOTIFY selectionChanged)
public:
    enum Role : quint16 {
        // "image://codeicon/<language>" for a code file (CodeIcons), else
        // "image://fileicon/<path>": the system's icon (FileIcons).
        IconSourceRole = Qt::UserRole + 100,
        IsFolderRole,
        FileUrlRole,
        SelectedRole,
    };
    Q_ENUM(Role)

    explicit FileTree(QObject *parent = nullptr);
    ~FileTree() override;

    [[nodiscard]] QUrl folder() const { return m_folder; }
    [[nodiscard]] QUrl parentFolder() const;
    void setFolder(const QUrl &url);
    [[nodiscard]] bool showHidden() const;
    void setShowHidden(bool show);
    [[nodiscard]] QModelIndex rootIndex() const;
    [[nodiscard]] bool remote() const { return m_folder.scheme() == QLatin1String("ssh"); }
    [[nodiscard]] QStringList packages() const { return m_packages; }
    void setPackages(const QStringList &packages);
    // `file` is in the folder (at any depth).
    Q_INVOKABLE [[nodiscard]] bool contains(const QUrl &file) const;
    // The entry of `file`, invalid when it is not in the folder. The folders
    // on the way are read in full (TreeView reads a folder only when it has
    // no entries yet, and this one would have one).
    Q_INVOKABLE [[nodiscard]] QModelIndex indexOf(const QUrl &file);
    // For QML, which cannot ask a QModelIndex.
    Q_INVOKABLE [[nodiscard]] static bool isValid(const QModelIndex &index) noexcept { return index.isValid(); }

    [[nodiscard]] QList<QUrl> selection() const { return m_selected; }
    [[nodiscard]] QUrl selected() const { return m_selected.isEmpty() ? QUrl{} : m_selected.last(); }
    // A click: only `url` selected (none when empty). ⌘-click: `url` in or out of the selection.
    Q_INVOKABLE void select(const QUrl &url);
    // The row at `index` (a view's, as TreeView.index() gives) is selected.
    Q_INVOKABLE [[nodiscard]] bool isSelectedAt(const QModelIndex &index) const;
    Q_INVOKABLE void toggleSelected(const QUrl &url);
    // ⇧-click: the rows of `view` (the TreeView) from the last one clicked to `url`, as the Finder's.
    Q_INVOKABLE void selectThrough(QObject *view, const QUrl &url);
    // A drag from the tree's empty space: the rows of `view` between `first` and `last` (either may be past the ends).
    Q_INVOKABLE void selectRows(QObject *view, qint32 first, qint32 last);

    // The folder `url` is, or the one it is in: where a new file or a paste goes.
    Q_INVOKABLE [[nodiscard]] QUrl folderFor(const QUrl &url) const;
    // `url` is a folder (here, or one the tree has listed on its host).
    Q_INVOKABLE [[nodiscard]] bool isFolder(const QUrl &url) const;
    // Each returns the new entry, or an empty URL (and errorOccurred()).
    Q_INVOKABLE QUrl createFile(const QUrl &folder);
    Q_INVOKABLE QUrl createFolder(const QUrl &folder);
    Q_INVOKABLE QUrl rename(const QUrl &url, const QString &name);
    Q_INVOKABLE QUrl duplicate(const QUrl &url);
    Q_INVOKABLE bool moveToTrash(const QUrl &url);
    // The same for several entries (the selection): the last one made; for the Trash, whether any went.
    Q_INVOKABLE QUrl duplicateAll(const QList<QUrl> &urls);
    Q_INVOKABLE bool trashAll(const QList<QUrl> &urls);
    // A drop from a drag into the tree: `url` copied or moved into `folder`.
    // Each returns the new entry (or `url` when it stays), or an empty URL
    // (and errorOccurred()).
    Q_INVOKABLE QUrl copyInto(const QUrl &url, const QUrl &folder);
    Q_INVOKABLE QUrl moveInto(const QUrl &url, const QUrl &folder);
    Q_INVOKABLE QUrl copyAllInto(const QList<QUrl> &urls, const QUrl &folder);
    Q_INVOKABLE QUrl moveAllInto(const QList<QUrl> &urls, const QUrl &folder);
    // Puts `urls` on the clipboard as files (the Finder pastes them too); cut
    // ones move when pasted here.
    Q_INVOKABLE void copy(const QList<QUrl> &urls, bool cut);
    // The clipboard holds files (here, or on a host).
    Q_INVOKABLE [[nodiscard]] static bool canPaste();
    // Copies (moves, when cut here) the clipboard's files into `folder`; the last one pasted.
    Q_INVOKABLE QUrl paste(const QUrl &folder);
    // Their paths, one per line (a host's file: its path there).
    Q_INVOKABLE static void copyPath(const QList<QUrl> &urls);
    Q_INVOKABLE static void revealInFinder(const QUrl &url);
    // An entry's icon (IconSourceRole): a code file's, else the system's.
    [[nodiscard]] static QString iconSource(const QString &path, bool folder);
    // A package's own icon (an app's): by its path.
    [[nodiscard]] static QString packageIconSource(const QString &path);

    [[nodiscard]] QVariant data(const QModelIndex &index, qint32 role) const override;
    [[nodiscard]] bool hasChildren(const QModelIndex &parent) const override;
    [[nodiscard]] QHash<qint32, QByteArray> roleNames() const override;

signals:
    void folderChanged();
    void showHiddenChanged();
    void packagesChanged();
    void rootIndexChanged();
    // The entries of the folder `url` were read (they arrive from another thread).
    void folderLoaded(const QUrl &url);
    void errorOccurred(const QString &message);
    // `from` (a file or folder) is now `to`.
    void moved(const QUrl &from, const QUrl &to);
    void selectionChanged();

protected:
    [[nodiscard]] bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;
    [[nodiscard]] bool filterAcceptsColumn(qint32 column, const QModelIndex &parent) const override;
    [[nodiscard]] bool filterAcceptsRow(qint32 sourceRow, const QModelIndex &sourceParent) const override;

private:
    [[nodiscard]] bool isFolderAt(const QModelIndex &source) const;
    [[nodiscard]] bool isPackage(const QString &name) const;
    [[nodiscard]] QString nameAt(const QModelIndex &source) const;
    [[nodiscard]] QUrl urlAt(const QModelIndex &source) const;
    void setSelection(QList<QUrl> urls);
    // `url`'s entry among the rows listed (its folders read, with `read`); invalid when not listed yet.
    [[nodiscard]] QModelIndex listedIndex(const QUrl &url, bool read);
    [[nodiscard]] remote::Connection *connection();
    // `name` in the host's `folder`, or with `suffix` and a number until free there.
    [[nodiscard]] QString remoteFreeName(const QString &folder, const QString &name, const QString &suffix = {}) const;
    // `method` with `params` on the host; a failure is reported and `folder`
    // listed again. Done, a move from `from` to `to` (when given) is told
    // (moved()), and with `relist` `folder` listed again (folders made on the way).
    void
    ask(const QString &method,
        const QJsonObject &params,
        const QString &folder,
        const QUrl &from = {},
        const QUrl &to = {},
        bool relist = false);
    QUrl remoteCreate(const QUrl &folder, bool isFolder);
    QUrl remoteRename(const QUrl &url, const QString &name);
    // `file` (empty) replaced by the folder `folder`, in `parent` or under it.
    void remoteFileIntoFolder(const QString &file, const QString &folder, const QString &parent);
    QUrl remoteCopy(const QUrl &url, const QString &folder, bool move);

    // Before m_files, which uses it.
    NoFileIcons m_noIcons;
    QFileSystemModel m_files;
    remote::RemoteTree m_remote;
    QCollator m_collator;
    QUrl m_folder;
    QStringList m_packages;
    // The files cut here, until pasted.
    QList<QUrl> m_cut;
    QList<QUrl> m_selected;
    // Where a ⇧-click's rows start: the entry clicked last.
    QUrl m_anchor;
    // The folder and the folders above it, in m_files: their siblings are left out.
    QList<QPersistentModelIndex> m_chain;
};

} // namespace kode
