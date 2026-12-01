#pragma once

#include <Kode/Sdk/kodesdk_export.h>

#include <QObject>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::sdk
{

// What Kode gives a viewer (`viewer`, docs/PLUGINS.md section 8): its file,
// and Kode's saving: `modified` (set by the viewer) shows in Kode and makes
// closing ask "Save changes?"; Save asks the viewer (saveRequested()), which
// answers with saveFinished() once written.
class KODE_SDK_EXPORT ViewerRef : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Kode gives a viewer its ViewerRef.")
    Q_PROPERTY(QUrl url READ url NOTIFY urlChanged)
    Q_PROPERTY(bool modified READ modified WRITE setModified NOTIFY modifiedChanged)
public:
    explicit ViewerRef(QObject *parent = nullptr);

    [[nodiscard]] virtual QUrl url() const = 0;
    [[nodiscard]] virtual bool modified() const = 0;
    virtual void setModified(bool modified) = 0;
    // After saveRequested(): empty `error`, written (no longer modified); else why not.
    Q_INVOKABLE virtual void saveFinished(const QString &error) = 0;

signals:
    void urlChanged();
    void modifiedChanged();
    void saveRequested();
};

} // namespace kode::sdk
