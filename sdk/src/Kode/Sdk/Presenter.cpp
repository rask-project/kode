#include "Presenter.h"

#include "DocumentRef.h"

namespace kode::sdk
{

Presenter::Presenter(QObject *parent) : QObject{parent} {}

void Presenter::setDocument(DocumentRef *document)
{
    if (m_document == document) {
        return;
    }
    m_document = document;
    emit documentChanged();
}

} // namespace kode::sdk
