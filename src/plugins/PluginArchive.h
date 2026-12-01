#pragma once

#include <QObject>
#include <QString>

#include <memory>

class QProcess;
class QTemporaryDir;

namespace kode
{

// A plugin's zip installed into the installed plugins' folder (docs/PLUGINS.md,
// "Installing"): its entries checked first (one folder, no absolute or ".."
// paths), unpacked by ditto into a hidden folder beside the plugins, no links,
// its manifest read; then its folder put in place of an older one of its id,
// by renaming. One run per object.
class PluginArchive : public QObject
{
    Q_OBJECT
public:
    PluginArchive(QString zip, QString installed, qint32 sdkMajor, qint32 sdkMinor, QObject *parent = nullptr);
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
    void listed();
    void unpacked();
    // The unpacked folder in place of the installed one; why not.
    [[nodiscard]] QString putInPlace(const QString &folder, const QString &id) const;
    void fail(const QString &error);

    std::unique_ptr<QProcess> m_process;
    std::unique_ptr<QTemporaryDir> m_staging;
    QString m_zip;
    QString m_installed;
    // The zip's one folder.
    QString m_top;
    qint32 m_sdkMajor{0};
    qint32 m_sdkMinor{0};
};

} // namespace kode
