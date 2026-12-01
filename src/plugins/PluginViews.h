#pragma once

#include "EditorView.h"
#include "InlineSuggester.h"
#include "LinePresenter.h"

#include <Kode/Sdk/ViewRef.h>
#include <Kode/Sdk/ViewerRef.h>

#include <QPointer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

class Document;

namespace sdk
{
class Presenter;
class Suggester;
} // namespace sdk

// A plugin's presenter for one document (Plugins::presenterFor()), as an
// EditorView takes it: owns it.
class PluginPresenter : public LinePresenter
{
    Q_OBJECT
public:
    // `key`: the plugin and its component; `presenter` becomes its child.
    PluginPresenter(QString key, sdk::Presenter &presenter, QObject *parent = nullptr);

    [[nodiscard]] const QString &key() const noexcept { return m_key; }
    [[nodiscard]] sdk::LineLook look(qsizetype line) override;

private:
    QPointer<sdk::Presenter> m_presenter;
    QString m_key;
};

// A plugin's suggester for one document (Plugins::suggesterFor()), as an
// EditorView takes it; the suggester is shared by every document's.
class PluginSuggester : public InlineSuggester
{
    Q_OBJECT
public:
    // `key`: the plugin and its component; `serial`: this one's, telling its tickets apart.
    PluginSuggester(
        QString key,
        sdk::Suggester &suggester,
        sdk::DocumentRef *document,
        qint64 serial,
        QObject *parent = nullptr
    );

    [[nodiscard]] const QString &key() const noexcept { return m_key; }
    qint64 request(qint64 position, bool asked) override;
    void cancel(qint64 ticket) override;
    void accepted(qint64 position, const QString &text) override;

private:
    QPointer<sdk::Suggester> m_suggester;
    QPointer<sdk::DocumentRef> m_document;
    QString m_key;
    qint64 m_serial{0};
    qint64 m_count{0};
};

// A split's editor as a plugin's toolbar gets it (`view`): EditorPane's.
class PluginView : public sdk::ViewRef
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PluginView)
    Q_PROPERTY(kode::EditorView *editor READ editor WRITE setEditor NOTIFY editorChanged)
    // The document it shows (Kode's).
    Q_PROPERTY(kode::Document *target READ target WRITE setTarget NOTIFY documentChanged)
public:
    explicit PluginView(QObject *parent = nullptr);

    [[nodiscard]] EditorView *editor() const { return m_editor.data(); }
    void setEditor(EditorView *editor);
    [[nodiscard]] Document *target() const { return m_target.data(); }
    void setTarget(Document *target);

    [[nodiscard]] sdk::DocumentRef *document() const override;
    [[nodiscard]] qint64 cursorPosition() const override;
    [[nodiscard]] qint64 selectionStart() const override;
    [[nodiscard]] qint64 selectionEnd() const override;
    [[nodiscard]] bool presenting() const override;
    void setPresenting(bool presenting) override;
    void select(qint64 start, qint64 end) override;
    bool edit(const QList<sdk::Edit> &edits, qint64 selectStart, qint64 selectEnd) override;
    void focus() override;

signals:
    void editorChanged();

private:
    QPointer<EditorView> m_editor;
    QPointer<Document> m_target;
};

// A viewed document as its viewer sees it (sdk::ViewerRef): one per split
// showing it, each with its own unsaved changes.
class PluginViewer : public sdk::ViewerRef
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PluginViewer)
    Q_PROPERTY(kode::Document *target READ target WRITE setTarget NOTIFY urlChanged)
public:
    explicit PluginViewer(QObject *parent = nullptr);
    ~PluginViewer() override;
    PluginViewer(const PluginViewer &) = delete;
    PluginViewer &operator=(const PluginViewer &) = delete;
    PluginViewer(PluginViewer &&) = delete;
    PluginViewer &operator=(PluginViewer &&) = delete;

    [[nodiscard]] Document *target() const { return m_target.data(); }
    void setTarget(Document *target);

    [[nodiscard]] QUrl url() const override;
    [[nodiscard]] sdk::DocumentRef *document() const override;
    [[nodiscard]] bool modified() const override;
    void setModified(bool modified) override;
    void saveFinished(const QString &error) override;
    // Kode's menus, while its split is active.
    Q_INVOKABLE void undo() { emit undoRequested(); }
    Q_INVOKABLE void redo() { emit redoRequested(); }
    Q_INVOKABLE void zoom(qint32 step) { emit zoomRequested(step); }

private:
    QPointer<Document> m_target;
    QMetaObject::Connection m_saving;
    QMetaObject::Connection m_moved;
};

} // namespace kode
