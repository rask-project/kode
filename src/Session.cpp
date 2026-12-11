#include "Session.h"

#include <algorithm>
#include <iterator>

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>

namespace kode
{

namespace
{

const QString foldersKey{QStringLiteral("session/folders")};
// The app-wide session of earlier versions.
const QString oldStateKey{QStringLiteral("session/state")};
const QString relaunchKey{QStringLiteral("session/relaunch")};

QJsonObject folders(const QSettings &settings)
{
    return QJsonDocument::fromJson(settings.value(foldersKey).toByteArray()).object();
}

} // namespace

Session::Session(QObject *parent) : QObject(parent)
{
    connect(qApp, &QCoreApplication::aboutToQuit, this, &Session::startAgain);
}

QVariantMap Session::folderState(const QUrl &folder)
{
    return folders(QSettings{}).value(folder.toString()).toObject().toVariantMap();
}

void Session::saveFolder(const QUrl &folder, const QVariantMap &state)
{
    QSettings settings;
    QJsonObject all{folders(settings)};
    all.insert(folder.toString(), QJsonObject::fromVariantMap(state));
    settings.setValue(foldersKey, QJsonDocument{all}.toJson(QJsonDocument::Compact));
    settings.remove(oldStateKey);
}

void Session::relaunch(const QList<QUrl> &folders)
{
    QStringList kept;
    kept.reserve(folders.size());
    std::ranges::transform(folders, std::back_inserter(kept), [](const QUrl &folder) { return folder.toString(); });
    QSettings settings;
    settings.setValue(relaunchKey, kept);
    settings.sync();
}

QList<QUrl> Session::takeRelaunch()
{
    QSettings settings;
    const QStringList kept{settings.value(relaunchKey).toStringList()};
    settings.remove(relaunchKey);
    QList<QUrl> folders;
    folders.reserve(kept.size());
    std::ranges::transform(kept, std::back_inserter(folders), [](const QString &folder) { return QUrl{folder}; });
    return folders;
}

void Session::startAgain()
{
    if (!QSettings{}.contains(relaunchKey)) {
        return;
    }
    // Contents/MacOS/Kode → Kode.app; a new instance, this one quitting.
    QDir bundle{QCoreApplication::applicationDirPath()};
    bundle.cd(QStringLiteral("../.."));
    QStringList arguments{QStringLiteral("-n"), bundle.absolutePath()};
    if (const QStringList given{QCoreApplication::arguments().mid(1)}; !given.isEmpty()) {
        arguments.append(QStringLiteral("--args"));
        arguments.append(given);
    }
    QProcess::startDetached(QStringLiteral("/usr/bin/open"), arguments);
}

} // namespace kode
