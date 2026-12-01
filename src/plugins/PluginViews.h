#pragma once

#include "EditorView.h"
#include "LinePresenter.h"

#include <Kode/Sdk/ViewRef.h>

#include <QPointer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

class Document;

namespace sdk
{
class Presenter;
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

} // namespace kode
