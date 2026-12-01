#include "PluginViews.h"

#include "Document.h"
#include "EditorView.h"
#include "PluginHost.h"

#include <Kode/Sdk/Presenter.h>

#include <algorithm>

namespace kode
{

PluginPresenter::PluginPresenter(QString key, sdk::Presenter &presenter, QObject *parent)
    : LinePresenter{parent}
    , m_presenter{&presenter}
    , m_key{std::move(key)}
{
    presenter.setParent(this);
    connect(&presenter, &sdk::Presenter::changed, this, &LinePresenter::changed);
}

sdk::LineLook PluginPresenter::look(qsizetype line)
{
    return m_presenter != nullptr ? m_presenter->look(line) : sdk::LineLook{};
}

PluginView::PluginView(QObject *parent) : sdk::ViewRef{parent} {}

void PluginView::setEditor(EditorView *editor)
{
    if (m_editor == editor) {
        return;
    }
    if (m_editor != nullptr) {
        disconnect(m_editor, nullptr, this, nullptr);
    }
    m_editor = editor;
    if (editor != nullptr) {
        connect(editor, &EditorView::cursorChanged, this, &ViewRef::selectionChanged);
        connect(editor, &EditorView::selectionChanged, this, &ViewRef::selectionChanged);
        connect(editor, &EditorView::presenterChanged, this, &ViewRef::presentingChanged);
    }
    emit editorChanged();
    emit selectionChanged();
    emit presentingChanged();
}

void PluginView::setTarget(Document *target)
{
    if (m_target == target) {
        return;
    }
    m_target = target;
    emit documentChanged();
}

sdk::DocumentRef *PluginView::document() const
{
    auto *const host{qobject_cast<PluginHost *>(sdk::Host::instance())};
    return host != nullptr ? host->refFor(m_target.data()) : nullptr;
}

qint64 PluginView::cursorPosition() const
{
    return m_editor != nullptr ? m_editor->cursorPosition() : 0;
}

qint64 PluginView::selectionStart() const
{
    return m_editor != nullptr ? m_editor->selectionStart() : 0;
}

qint64 PluginView::selectionEnd() const
{
    return m_editor != nullptr ? m_editor->selectionEnd() : 0;
}

bool PluginView::presenting() const
{
    return m_editor != nullptr && m_editor->presenting();
}

void PluginView::setPresenting(bool presenting)
{
    if (m_editor != nullptr) {
        m_editor->setPresenting(presenting);
    }
}

void PluginView::select(qint64 start, qint64 end)
{
    if (m_editor != nullptr) {
        m_editor->select(start, end);
    }
}

bool PluginView::edit(const QList<sdk::Edit> &edits, qint64 selectStart, qint64 selectEnd)
{
    if (m_editor == nullptr || edits.isEmpty()) {
        return false;
    }
    QList<TextDocument::Change> changes;
    changes.reserve(edits.size());
    for (const sdk::Edit &edit : edits) {
        changes.emplace_back(
            TextDocument::Change{.range = {.position = edit.position, .count = edit.count}, .text = edit.text}
        );
    }
    std::ranges::sort(changes, {}, [](const TextDocument::Change &change) { return change.range.position; });
    const qint64 length{m_editor->length()};
    for (qsizetype index{0}; index < changes.size(); ++index) {
        const TextDocument::Range &range{changes.at(index).range};
        const bool fits{range.position >= 0 && range.count >= 0 && range.position + range.count <= length};
        const bool apart{
            index == 0 || changes.at(index - 1).range.position + changes.at(index - 1).range.count <= range.position
        };
        if (!fits || !apart) {
            return false;
        }
    }
    m_editor->applyChanges(changes, 0);
    m_editor->select(selectStart, selectEnd);
    return true;
}

void PluginView::focus()
{
    if (m_editor != nullptr) {
        m_editor->forceActiveFocus();
    }
}

} // namespace kode
