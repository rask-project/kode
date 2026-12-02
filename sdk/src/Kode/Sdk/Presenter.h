#pragma once

#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/LineLook.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QObject>
#include <QPointer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::sdk
{

// How a document's lines look in Kode's editor (a manifest's "presenters"):
// a plugin's C++ type deriving from it, made by Kode for each document of
// its syntaxes. Kode asks look() for the lines it lays out, after each edit
// too: answer from what is known of the text at `document`'s version.
class KODE_SDK_EXPORT Presenter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("A plugin's presenter derives from it, in C++.")
    Q_PROPERTY(kode::sdk::DocumentRef *document READ document NOTIFY documentChanged)
public:
    explicit Presenter(QObject *parent = nullptr);

    [[nodiscard]] DocumentRef *document() const { return m_document.data(); }
    // Kode's, once, before asking.
    void setDocument(DocumentRef *document);

    // How `line` (from 0) looks; on the GUI thread, for the lines in view: quick.
    [[nodiscard]] virtual LineLook look(qint64 line) = 0;

signals:
    void documentChanged();
    // Lines look otherwise for a reason other than an edit (a setting): every line laid out again.
    void changed();
    // Lines `first` to `last` look otherwise (after an edit, as the text reads now): only those. SDK 1.4.
    void linesChanged(qint64 first, qint64 last);

private:
    QPointer<DocumentRef> m_document;
};

} // namespace kode::sdk
