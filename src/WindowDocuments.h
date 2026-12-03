#pragma once

#include "Document.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

// The documents one window has open (OpenDocuments owns them): its
// documents pop-up, Ctrl+Tab, Close All and its folder's session. A file open
// in two windows is one document in both lists.
class WindowDocuments : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // Most recently shown first.
    Q_PROPERTY(QVariantList documents READ documents NOTIFY documentsChanged)
    // By name, for the documents menu.
    Q_PROPERTY(QVariantList sortedDocuments READ sortedDocuments NOTIFY documentsChanged)
    Q_PROPERTY(qint32 count READ count NOTIFY documentsChanged)
    Q_PROPERTY(bool anyModified READ anyModified NOTIFY anyModifiedChanged)
public:
    explicit WindowDocuments(QObject *parent = nullptr);

    [[nodiscard]] QVariantList documents() const;
    [[nodiscard]] QVariantList sortedDocuments() const;
    [[nodiscard]] qint32 count() const noexcept { return static_cast<qint32>(m_documents.size()); }
    [[nodiscard]] bool anyModified() const;

    // `document` is shown in the window: added, or moved to the front.
    Q_INVOKABLE void add(kode::Document *document);
    // Taken out of the window (closed, or closed here only): its splits show another.
    Q_INVOKABLE void remove(kode::Document *document);
    Q_INVOKABLE [[nodiscard]] bool contains(const kode::Document *document) const;
    // The most recent document other than `document`, or null.
    Q_INVOKABLE [[nodiscard]] kode::Document *other(const kode::Document *document) const;
    Q_INVOKABLE [[nodiscard]] QVariantList modifiedDocuments() const;
    // The files on this Mac, oldest first: reopened in order, the most recent ends on top.
    Q_INVOKABLE [[nodiscard]] QStringList files() const;

signals:
    void documentsChanged();
    void anyModifiedChanged();
    void removed(kode::Document *document);

private:
    QList<QPointer<Document>> m_documents;
};

} // namespace kode
