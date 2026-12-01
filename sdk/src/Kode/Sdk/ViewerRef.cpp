#include "ViewerRef.h"

namespace kode::sdk
{

ViewerRef::ViewerRef(QObject *parent) : QObject{parent} {}

void ViewerRef::setCanUndo(bool can)
{
    if (canUndo() == can) {
        return;
    }
    m_undo = can ? (m_undo | 1U) : (m_undo & ~1U);
    emit undoChanged();
}

void ViewerRef::setCanRedo(bool can)
{
    if (canRedo() == can) {
        return;
    }
    m_undo = can ? (m_undo | 2U) : (m_undo & ~2U);
    emit undoChanged();
}

} // namespace kode::sdk
