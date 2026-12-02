#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

// The plugins' places a window's folder shows (Plugins.sidebarPages): those
// without `folderContains`, and those with one of its names in the folder or
// a folder above it, as git finds a repository (here or on a host). Looked
// for again when the folder or the places change, and when Kode comes back
// to the front.
class FolderPlaces : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(QVariantList places READ places WRITE setPlaces NOTIFY placesChanged)
    Q_PROPERTY(QVariantList shown READ shown NOTIFY shownChanged)
public:
    explicit FolderPlaces(QObject *parent = nullptr);

    [[nodiscard]] QUrl folder() const { return m_folder; }
    void setFolder(const QUrl &folder);
    [[nodiscard]] QVariantList places() const { return m_places; }
    void setPlaces(const QVariantList &places);
    [[nodiscard]] QVariantList shown() const { return m_shown; }

    // Looks for the names again (one made meanwhile: git init).
    Q_INVOKABLE void check();

signals:
    void folderChanged();
    void placesChanged();
    void shownChanged();

private:
    // The places shown with `found` names.
    void show(const QStringList &found);

    QVariantList m_places;
    QVariantList m_shown;
    // The names found by the look under way.
    QStringList m_found;
    QUrl m_folder;
    // Its answers still to come.
    qint64 m_pending{0};
    // Answers to an older look are dropped.
    quint64 m_look{0U};
};

} // namespace kode
