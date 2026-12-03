#include "WindowDocuments.h"

#include <algorithm>
#include <ranges>

namespace kode
{

namespace
{

QVariantList toList(const QList<QPointer<Document>> &documents)
{
    QVariantList list;
    list.reserve(documents.size());
    std::ranges::transform(documents, std::back_inserter(list), [](const QPointer<Document> &document) {
        return QVariant::fromValue(document.get());
    });
    return list;
}

auto same(const Document *document)
{
    return [document](const QPointer<Document> &candidate) { return candidate.get() == document; };
}

} // namespace

WindowDocuments::WindowDocuments(QObject *parent) : QObject{parent} {}

QVariantList WindowDocuments::documents() const
{
    return toList(m_documents);
}

QVariantList WindowDocuments::sortedDocuments() const
{
    QList<QPointer<Document>> sorted{m_documents};
    std::ranges::sort(sorted, [](const QPointer<Document> &a, const QPointer<Document> &b) {
        return a->fileName().localeAwareCompare(b->fileName()) < 0;
    });
    return toList(sorted);
}

bool WindowDocuments::anyModified() const
{
    return std::ranges::any_of(m_documents, [](const QPointer<Document> &document) { return document->modified(); });
}

void WindowDocuments::add(Document *document)
{
    if (document == nullptr) {
        return;
    }
    const auto found{std::ranges::find_if(m_documents, same(document))};
    if (found == m_documents.begin() && found != m_documents.end()) {
        return;
    }
    if (found != m_documents.end()) {
        std::ranges::rotate(m_documents.begin(), found, std::next(found));
        emit documentsChanged();
        return;
    }
    m_documents.prepend(document);
    connect(document, &Document::fileUrlChanged, this, &WindowDocuments::documentsChanged);
    connect(document, &Document::modifiedChanged, this, &WindowDocuments::anyModifiedChanged);
    // Closed without passing here: never left behind as a null.
    connect(document, &QObject::destroyed, this, [this](const QObject *gone) {
        m_documents.removeIf([gone](const QPointer<Document> &candidate) {
            return candidate.isNull() || candidate.get() == gone;
        });
        emit documentsChanged();
    });
    emit documentsChanged();
    emit anyModifiedChanged();
}

void WindowDocuments::remove(Document *document)
{
    if (m_documents.removeIf(same(document)) == 0) {
        return;
    }
    disconnect(document, nullptr, this, nullptr);
    emit removed(document);
    emit documentsChanged();
    emit anyModifiedChanged();
}

bool WindowDocuments::contains(const Document *document) const
{
    return std::ranges::any_of(m_documents, same(document));
}

Document *WindowDocuments::other(const Document *document) const
{
    const auto found{std::ranges::find_if(m_documents, [document](const QPointer<Document> &candidate) {
        return candidate.get() != document;
    })};
    return found != m_documents.end() ? found->get() : nullptr;
}

QVariantList WindowDocuments::modifiedDocuments() const
{
    QList<QPointer<Document>> modified;
    std::ranges::copy_if(m_documents, std::back_inserter(modified), [](const QPointer<Document> &document) {
        return document->modified();
    });
    return toList(modified);
}

QStringList WindowDocuments::files() const
{
    QStringList files;
    for (const QPointer<Document> &document : std::ranges::reverse_view(m_documents)) {
        if (const QUrl file{document->fileUrl()}; file.isLocalFile()) {
            files.append(file.toString());
        }
    }
    return files;
}

} // namespace kode
