#include "FolderPlaces.h"

#include <Kode/Sdk/Files.h>

#include <QGuiApplication>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode
{

namespace
{

[[nodiscard]] QStringList namesOf(const QVariant &place)
{
    return place.toMap().value(u"folderContains"_s).toStringList();
}

// `folder`'s path and each folder above it, to the root.
[[nodiscard]] QStringList pathsUp(const QString &folder)
{
    QStringList paths;
    QString path{folder};
    while (path.endsWith(u'/') && path.size() > 1) {
        path.chop(1);
    }
    while (!path.isEmpty()) {
        paths.append(path);
        if (path == u"/"_s) {
            break;
        }
        const qsizetype slash{path.lastIndexOf(u'/')};
        path = slash <= 0 ? u"/"_s : path.left(slash);
    }
    return paths;
}

} // namespace

FolderPlaces::FolderPlaces(QObject *parent) : QObject{parent}
{
    // A repository made or removed meanwhile (git init).
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            check();
        }
    });
}

void FolderPlaces::setFolder(const QUrl &folder)
{
    if (folder == m_folder) {
        return;
    }
    m_folder = folder;
    emit folderChanged();
    check();
}

void FolderPlaces::setPlaces(const QVariantList &places)
{
    if (places == m_places) {
        return;
    }
    m_places = places;
    emit placesChanged();
    check();
}

void FolderPlaces::check()
{
    ++m_look;
    QStringList names;
    for (const QVariant &place : std::as_const(m_places)) {
        names.append(namesOf(place));
    }
    names.removeDuplicates();
    const QStringList paths{m_folder.isEmpty() ? QStringList{} : pathsUp(m_folder.path())};
    if (names.isEmpty() || paths.isEmpty()) {
        show({});
        return;
    }
    m_found.clear();
    m_pending = names.size() * paths.size();
    for (const QString &name : std::as_const(names)) {
        for (const QString &path : paths) {
            QUrl entry{m_folder};
            entry.setPath(path == u"/"_s ? u'/' + name : path + u'/' + name);
            sdk::Files::stat(
                entry,
                this,
                [this, look = m_look, name](const std::expected<sdk::FileEntry, QString> &stat) {
                    if (look != m_look) {
                        return;
                    }
                    if (stat && stat->exists() && !m_found.contains(name)) {
                        m_found.append(name);
                    }
                    if (--m_pending == 0) {
                        show(m_found);
                    }
                }
            );
        }
    }
}

void FolderPlaces::show(const QStringList &found)
{
    QVariantList shown;
    std::ranges::copy_if(m_places, std::back_inserter(shown), [&found](const QVariant &place) {
        const QStringList names{namesOf(place)};
        return names.isEmpty() ||
               std::ranges::any_of(names, [&found](const QString &name) { return found.contains(name); });
    });
    if (shown != m_shown) {
        m_shown = std::move(shown);
        emit shownChanged();
    }
}

} // namespace kode
