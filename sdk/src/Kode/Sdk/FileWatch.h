#pragma once

#include <Kode/Sdk/kodesdk_export.h>

#include <QList>
#include <QObject>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::sdk
{

// SDK 1.6: changes to files and folders here or on a host (git's .git and
// logs/HEAD): a folder's entries added, removed or renamed, a file's bytes
// or the file replaced. `changed()` names the watched URL; several may come
// for one change (wait a moment before reading). A path that does not exist
// yet is not watched.
class KODE_SDK_EXPORT FileWatch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QList<QUrl> urls READ urls WRITE setUrls NOTIFY urlsChanged)
public:
    explicit FileWatch(QObject *parent = nullptr);
    ~FileWatch() override;
    FileWatch(const FileWatch &) = delete;
    FileWatch &operator=(const FileWatch &) = delete;
    FileWatch(FileWatch &&) = delete;
    FileWatch &operator=(FileWatch &&) = delete;

    [[nodiscard]] QList<QUrl> urls() const { return m_urls; }
    void setUrls(const QList<QUrl> &urls);

signals:
    void urlsChanged();
    void changed(const QUrl &url);

private:
    QList<QUrl> m_urls;
};

} // namespace kode::sdk
