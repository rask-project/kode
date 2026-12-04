#include "PluginViews.h"

#include "Document.h"
#include "EditorView.h"
#include "PluginHost.h"

#include <Kode/Sdk/Presenter.h>
#include <Kode/Sdk/Suggester.h>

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
    connect(&presenter, &sdk::Presenter::linesChanged, this, &LinePresenter::linesChanged);
}

sdk::LineLook PluginPresenter::look(qsizetype line)
{
    return m_presenter != nullptr ? m_presenter->look(line) : sdk::LineLook{};
}

namespace
{

// Each adapter's tickets: its serial times this, plus its count.
constexpr qint64 ticketsPerSerial{0x1'0000'0000};

} // namespace

PluginSuggester::PluginSuggester(
    QString key,
    sdk::Suggester &suggester,
    sdk::DocumentRef *document,
    qint64 serial,
    QObject *parent
)
    : InlineSuggester{parent}
    , m_suggester{&suggester}
    , m_document{document}
    , m_key{std::move(key)}
    , m_serial{serial}
{
    connect(&suggester, &sdk::Suggester::answered, this, [this](qint64 ticket, const QString &text) {
        if (ticket / ticketsPerSerial == m_serial) {
            emit suggested(ticket, text);
        }
    });
}

qint64 PluginSuggester::request(qint64 position, bool asked)
{
    const qint64 ticket{(m_serial * ticketsPerSerial) + (++m_count)};
    if (m_suggester != nullptr && m_document != nullptr) {
        m_suggester->request(ticket, m_document, position, asked);
    }
    return ticket;
}

void PluginSuggester::cancel(qint64 ticket)
{
    if (m_suggester != nullptr) {
        m_suggester->cancel(ticket);
    }
}

void PluginSuggester::accepted(qint64 position, const QString &text)
{
    if (m_suggester != nullptr && m_document != nullptr) {
        m_suggester->accepted(m_document, position, text);
    }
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
        connect(editor, &EditorView::escapePressed, this, &ViewRef::escapePressed);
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

PluginViewer::PluginViewer(QObject *parent) : sdk::ViewerRef{parent} {}

PluginViewer::~PluginViewer()
{
    setTarget(nullptr);
}

void PluginViewer::setTarget(Document *target)
{
    if (m_target == target) {
        return;
    }
    if (!m_target.isNull()) {
        m_target->setViewModified(this, false);
        disconnect(m_saving);
        disconnect(m_moved);
    }
    m_target = target;
    if (target != nullptr) {
        m_saving = connect(target, &Document::viewSaveRequested, this, [this] {
            if (modified()) {
                emit saveRequested();
            }
        });
        m_moved = connect(target, &Document::fileUrlChanged, this, &PluginViewer::urlChanged);
    }
    emit urlChanged();
    emit modifiedChanged();
}

QUrl PluginViewer::url() const
{
    return m_target.isNull() ? QUrl{} : m_target->fileUrl();
}

sdk::DocumentRef *PluginViewer::document() const
{
    if (m_target.isNull() || !m_target->viewer().isEmpty()) {
        return nullptr;
    }
    auto *const host{qobject_cast<PluginHost *>(sdk::Host::instance())};
    return host != nullptr ? host->refFor(m_target.data()) : nullptr;
}

bool PluginViewer::modified() const
{
    return !m_target.isNull() && m_target->viewModified(this);
}

void PluginViewer::setModified(bool modified)
{
    // A preview's text is modified as Kode's.
    if (m_target.isNull() || m_target->viewer().isEmpty() || this->modified() == modified) {
        return;
    }
    m_target->setViewModified(this, modified);
    emit modifiedChanged();
}

void PluginViewer::saveFinished(const QString &error)
{
    if (m_target.isNull()) {
        return;
    }
    const bool was{modified()};
    m_target->viewSaved(this, error);
    if (was != modified()) {
        emit modifiedChanged();
    }
}

} // namespace kode
