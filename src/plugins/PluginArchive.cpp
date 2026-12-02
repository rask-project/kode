#include "PluginArchive.h"

#include "Manifest.h"

#include <Kode/Sdk/Http.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

#include <algorithm>
#include <iterator>
#include <utility>

using namespace Qt::StringLiterals;

namespace kode
{

namespace
{

// What a zip made by the Finder adds (resource forks), ignored.
const QString finderExtras{u"__MACOSX/"_s};
// A release's zip in the staging folder: not a plugin's id (a dot).
const QString downloadName{u".download.zip"_s};
// Seconds without data before a download fails.
constexpr double downloadTimeout{60};

} // namespace

PluginArchive::PluginArchive(QString zip, QString installed, qint32 sdkMajor, qint32 sdkMinor, QObject *parent)
    : QObject{parent}
    , m_zip{std::move(zip)}
    , m_installed{std::move(installed)}
    , m_sdkMajor{sdkMajor}
    , m_sdkMinor{sdkMinor}
{}

PluginArchive::PluginArchive(
    QString id,
    plugins::Release release,
    QString installed,
    qint32 sdkMajor,
    qint32 sdkMinor,
    QObject *parent
)
    : QObject{parent}
    , m_release{std::move(release)}
    , m_installed{std::move(installed)}
    , m_id{std::move(id)}
    , m_sdkMajor{sdkMajor}
    , m_sdkMinor{sdkMinor}
{}

PluginArchive::~PluginArchive() = default;

void PluginArchive::start()
{
    if (!m_id.isEmpty()) {
        download();
        return;
    }
    if (!QFileInfo{m_zip}.isFile()) {
        fail(tr("The file is not there."));
        return;
    }
    list();
}

void PluginArchive::download()
{
    if (!stage()) {
        return;
    }
    m_zip = QDir{m_staging->path()}.filePath(downloadName);
    m_download = std::make_unique<QFile>(m_zip);
    if (!m_download->open(QIODevice::WriteOnly)) {
        fail(m_download->errorString());
        return;
    }
    m_hash = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    m_reply.reset(sdk::Http::send({.url = m_release.url, .timeout = downloadTimeout}).release());
    connect(m_reply.get(), &sdk::HttpReply::readyRead, this, &PluginArchive::received);
    connect(m_reply.get(), &sdk::HttpReply::finished, this, &PluginArchive::downloaded);
}

void PluginArchive::received()
{
    const QByteArray data{m_reply->readAll()};
    if (m_download->size() + data.size() > m_release.size) {
        dropDownload(tr("The download is larger than the list says."));
        return;
    }
    m_hash->addData(data);
    if (m_download->write(data) != data.size()) {
        dropDownload(m_download->errorString());
    }
}

void PluginArchive::downloaded()
{
    received();
    if (m_reply == nullptr) {
        return;
    }
    const QString error{m_reply->error()};
    const qint32 status{m_reply->status()};
    dropDownload({});
    if (!error.isEmpty()) {
        fail(tr("It could not be downloaded: %1").arg(error));
        return;
    }
    if (status != 200) {
        fail(tr("It could not be downloaded (HTTP %1).").arg(status));
        return;
    }
    if (m_download->size() != m_release.size || m_hash->result().toHex() != m_release.sha256) {
        fail(tr("The download is not the one the list names."));
        return;
    }
    m_download->close();
    list();
}

void PluginArchive::dropDownload(const QString &error)
{
    // From its own signal: it goes once that returns.
    disconnect(m_reply.get(), nullptr, this, nullptr);
    m_reply.reset();
    if (!error.isEmpty()) {
        fail(error);
    }
}

bool PluginArchive::stage()
{
    if (m_staging != nullptr) {
        return true;
    }
    if (!QDir{}.mkpath(m_installed)) {
        fail(tr("%1 cannot be made.").arg(m_installed));
        return false;
    }
    m_staging = std::make_unique<QTemporaryDir>(QDir{m_installed}.filePath(u".install-XXXXXX"_s));
    if (!m_staging->isValid()) {
        fail(m_staging->errorString());
        return false;
    }
    return true;
}

void PluginArchive::list()
{
    m_process = std::make_unique<QProcess>();
    connect(m_process.get(), &QProcess::finished, this, &PluginArchive::listed);
    connect(m_process.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            fail(tr("%1 could not run.").arg(m_process->program()));
        }
    });
    m_process->start(u"/usr/bin/zipinfo"_s, {u"-1"_s, m_zip});
}

void PluginArchive::listed()
{
    const QStringList listing{QString::fromUtf8(m_process->readAllStandardOutput()).split(u'\n', Qt::SkipEmptyParts)};
    QStringList names;
    std::ranges::copy_if(listing, std::back_inserter(names), [](const QString &name) {
        return !name.startsWith(finderExtras);
    });
    if (m_process->exitStatus() != QProcess::NormalExit || m_process->exitCode() != 0 || names.isEmpty()) {
        fail(tr("It is not a zip file."));
        return;
    }
    m_top = names.constFirst().section(u'/', 0, 0);
    const bool oneFolder{std::ranges::all_of(names, [this](const QString &name) {
        return !name.startsWith(u'/') && name.contains(u'/') && name.section(u'/', 0, 0) == m_top &&
               !name.split(u'/').contains(u".."_s);
    })};
    if (m_top.isEmpty() || m_top.startsWith(u'.') || !oneFolder) {
        fail(tr("It must hold one folder, the plugin's."));
        return;
    }
    if (!stage()) {
        return;
    }
    m_process = std::make_unique<QProcess>();
    connect(m_process.get(), &QProcess::finished, this, &PluginArchive::unpacked);
    // Chosen by the user: without the quarantine, which would refuse its library.
    m_process->start(u"/usr/bin/ditto"_s, {u"-x"_s, u"-k"_s, u"--noqtn"_s, m_zip, m_staging->path()});
}

void PluginArchive::unpacked()
{
    if (m_process->exitStatus() != QProcess::NormalExit || m_process->exitCode() != 0) {
        fail(tr("It could not be unpacked: %1").arg(QString::fromUtf8(m_process->readAllStandardError()).trimmed()));
        return;
    }
    const QString folder{QDir{m_staging->path()}.filePath(m_top)};
    QDirIterator entries{
        folder,
        QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
        QDirIterator::Subdirectories
    };
    while (entries.hasNext()) {
        if (entries.nextFileInfo().isSymLink()) {
            fail(tr("It holds links, which a plugin may not."));
            return;
        }
    }
    QFile file{QDir{folder}.filePath(u"kode-plugin.json"_s)};
    if (!file.open(QIODevice::ReadOnly)) {
        fail(tr("It has no kode-plugin.json."));
        return;
    }
    const auto manifest{plugins::readManifest(file.readAll(), m_sdkMajor, m_sdkMinor)};
    if (!manifest) {
        fail(manifest.error());
        return;
    }
    if (manifest->id != m_top) {
        fail(tr("Its id, %1, is not its folder's name.").arg(manifest->id));
        return;
    }
    if (!m_id.isEmpty() && (manifest->id != m_id || manifest->version != m_release.version)) {
        fail(tr("It is not the plugin the list names."));
        return;
    }
    if (const QString error{putInPlace(folder, manifest->id)}; !error.isEmpty()) {
        fail(error);
        return;
    }
    m_download.reset();
    m_staging.reset();
    emit finished(manifest->id, {});
}

QString PluginArchive::putInPlace(const QString &folder, const QString &id) const
{
    const QString target{QDir{m_installed}.filePath(id)};
    // The older one goes with the staging folder.
    const QString previous{QDir{m_staging->path()}.filePath(u".previous"_s)};
    const bool replacing{QFileInfo::exists(target)};
    if (replacing && !QDir{}.rename(target, previous)) {
        return tr("%1 cannot be replaced.").arg(target);
    }
    if (!QDir{}.rename(folder, target)) {
        if (replacing) {
            QDir{}.rename(previous, target);
        }
        return tr("%1 cannot be made.").arg(target);
    }
    return {};
}

void PluginArchive::fail(const QString &error)
{
    m_download.reset();
    m_staging.reset();
    emit finished({}, error);
}

} // namespace kode
