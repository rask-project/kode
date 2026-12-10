#pragma once

#include <Kode/Sdk/Types.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QByteArray>
#include <QJSValue>
#include <QList>
#include <QObject>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <expected>
#include <functional>

namespace kode::sdk
{

// Files by URL, here (file://) or on a host (ssh://, through its agent):
// a plugin's only way to a project's files, so that it works on both. Each
// answer comes on the GUI thread, unless `context` was destroyed first.
// In QML, callbacks take (error, value): error empty on success.
class KODE_SDK_EXPORT Files : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit Files(QObject *parent = nullptr);

    static void
    read(const QUrl &file, const QObject *context, std::function<void(std::expected<QByteArray, QString>)> done);
    // Replaces the file at once, making its folders.
    static void write(
        const QUrl &file,
        const QByteArray &bytes,
        const QObject *context,
        std::function<void(std::expected<void, QString>)> done
    );
    // A missing file is an entry that does not exist, not an error.
    static void
    stat(const QUrl &url, const QObject *context, std::function<void(std::expected<FileEntry, QString>)> done);
    static void list(
        const QUrl &folder,
        const QObject *context,
        std::function<void(std::expected<QList<FileEntry>, QString>)> done
    );
    // SDK 1.13: the files under `folder` whose name matches `query`, best
    // first, as Kode's Find File (⌘K) finds them (build folders, .git and
    // node_modules aside; a host's listed there); at most `limit`. A newer
    // find answers an older one still waiting with nothing.
    static void find(
        const QUrl &folder,
        const QString &query,
        qint32 limit,
        const QObject *context,
        const std::function<void(QList<QUrl>)> &done
    );
    // SDK 1.6: a file or folder to the Trash (on a host, its own).
    static void trash(const QUrl &url, const QObject *context, std::function<void(std::expected<void, QString>)> done);
    // SDK 1.6: the sidebar's decorations of the files under `folder`,
    // replacing its last ones (empty: none).
    static void decorate(const QUrl &folder, const QList<FileDecoration> &files);

    // callback(error)
    Q_INVOKABLE void trash(const QUrl &url, const QJSValue &callback);
    // callback(error, text): read as UTF-8.
    Q_INVOKABLE void readText(const QUrl &file, const QJSValue &callback);
    // callback(error)
    Q_INVOKABLE void writeText(const QUrl &file, const QString &text, const QJSValue &callback);
    // callback(error, {name, size, folder, exists})
    Q_INVOKABLE void stat(const QUrl &url, const QJSValue &callback);
    // callback(error, [{name, size, folder, exists}…])
    Q_INVOKABLE void list(const QUrl &folder, const QJSValue &callback);
};

} // namespace kode::sdk
