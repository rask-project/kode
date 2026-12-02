#pragma once

#include "PluginIndex.h"

#include <QCryptographicHash>
#include <QObject>
#include <QString>

#include <memory>

class QFile;
class QProcess;
class QTemporaryDir;

namespace kode::sdk
{
class HttpReply;
} // namespace kode::sdk

namespace kode
{

// A plugin's zip installed into the installed plugins' folder (docs/PLUGINS.md,
// "Installing"): its entries checked first (one folder, no absolute or ".."
// paths), unpacked by ditto into a hidden folder beside the plugins, no links,
// its manifest read; then its folder put in place of an older one of its id,
// by renaming. One run per object. From the index, its release downloaded
// first (its size and SHA-256 checked), its manifest of that id and version.
class PluginArchive : public QObject
{
    Q_OBJECT
public:
    PluginArchive(QString zip, QString installed, qint32 sdkMajor, qint32 sdkMinor, QObject *parent = nullptr);
    PluginArchive(
        QString id,
        plugins::Release release,
        QString installed,
        qint32 sdkMajor,
        qint32 sdkMinor,
        QObject *parent = nullptr
    );
    ~PluginArchive() override;
    PluginArchive(const PluginArchive &) = delete;
    PluginArchive &operator=(const PluginArchive &) = delete;
    PluginArchive(PluginArchive &&) = delete;
    PluginArchive &operator=(PluginArchive &&) = delete;

    void start();

signals:
    // The plugin `id` installed; else why not (`error`).
    void finished(const QString &id, const QString &error);

private:
    void download();
    void received();
    void downloaded();
    // The reply gone (later: it may be emitting); `error`: failed.
    void dropDownload(const QString &error);
    // The zip listed by zipinfo, then listed().
    void list();
    // The hidden folder beside the plugins; false: failed.
    [[nodiscard]] bool stage();
    void listed();
    void unpacked();
    // The unpacked folder in place of the installed one; why not.
    [[nodiscard]] QString putInPlace(const QString &folder, const QString &id) const;
    void fail(const QString &error);

    std::unique_ptr<QProcess> m_process;
    std::unique_ptr<QTemporaryDir> m_staging;
    struct DeleteLater {
        void operator()(QObject *object) const { object->deleteLater(); }
    };

    std::unique_ptr<sdk::HttpReply, DeleteLater> m_reply;
    std::unique_ptr<QFile> m_download;
    std::unique_ptr<QCryptographicHash> m_hash;
    plugins::Release m_release;
    QString m_zip;
    QString m_installed;
    // From the index: the id it must have; empty: a zip from disk.
    QString m_id;
    // The zip's one folder.
    QString m_top;
    qint32 m_sdkMajor{0};
    qint32 m_sdkMinor{0};
};

} // namespace kode
