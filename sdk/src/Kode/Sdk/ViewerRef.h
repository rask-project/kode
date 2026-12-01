#pragma once

#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QObject>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::sdk
{

// What Kode gives a viewer (`viewer`, docs/PLUGINS.md section 8): its file,
// and Kode's saving: `modified` (set by the viewer) shows in Kode and makes
// closing ask "Save changes?"; Save asks the viewer (saveRequested()), which
// answers with saveFinished() once written. Kode's Undo, Redo and View's
// zoom act on it while its split is active (`canUndo`/`canRedo` set by it).
// A preview (`previews`) shows a text document instead: `document`, whose
// text it reads and edits; Kode saves and undoes that text itself.
class KODE_SDK_EXPORT ViewerRef : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Kode gives a viewer its ViewerRef.")
    Q_PROPERTY(QUrl url READ url NOTIFY urlChanged)
    // A preview's document; null for a viewer's file.
    Q_PROPERTY(kode::sdk::DocumentRef *document READ document NOTIFY urlChanged)
    Q_PROPERTY(bool modified READ modified WRITE setModified NOTIFY modifiedChanged)
    Q_PROPERTY(bool canUndo READ canUndo WRITE setCanUndo NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo WRITE setCanRedo NOTIFY undoChanged)
public:
    explicit ViewerRef(QObject *parent = nullptr);

    [[nodiscard]] virtual QUrl url() const = 0;
    [[nodiscard]] virtual DocumentRef *document() const = 0;
    [[nodiscard]] virtual bool modified() const = 0;
    virtual void setModified(bool modified) = 0;
    // After saveRequested(): empty `error`, written (no longer modified); else why not.
    Q_INVOKABLE virtual void saveFinished(const QString &error) = 0;
    [[nodiscard]] bool canUndo() const noexcept { return (m_undo & 1U) != 0U; }
    void setCanUndo(bool can);
    [[nodiscard]] bool canRedo() const noexcept { return (m_undo & 2U) != 0U; }
    void setCanRedo(bool can);

signals:
    void urlChanged();
    void modifiedChanged();
    void saveRequested();
    void undoChanged();
    void undoRequested();
    void redoRequested();
    // View > Bigger (1), Smaller (-1), Actual Size (0).
    void zoomRequested(qint32 step);

private:
    quint64 m_undo{0};
};

} // namespace kode::sdk
