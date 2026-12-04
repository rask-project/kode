#pragma once

#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/Types.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QList>
#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::sdk
{

// A split's editor, as Kode gives it to a plugin's toolbar (`view`): its
// document, caret and selection, edits there as one undo step.
class KODE_SDK_EXPORT ViewRef : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Kode gives a toolbar its view.")
    Q_PROPERTY(kode::sdk::DocumentRef *document READ document NOTIFY documentChanged)
    Q_PROPERTY(qint64 cursorPosition READ cursorPosition NOTIFY selectionChanged)
    Q_PROPERTY(qint64 selectionStart READ selectionStart NOTIFY selectionChanged)
    Q_PROPERTY(qint64 selectionEnd READ selectionEnd NOTIFY selectionChanged)
    // The document's presenter shows its lines (else their text as it is).
    Q_PROPERTY(bool presenting READ presenting WRITE setPresenting NOTIFY presentingChanged)
public:
    explicit ViewRef(QObject *parent = nullptr);

    [[nodiscard]] virtual DocumentRef *document() const = 0;
    [[nodiscard]] virtual qint64 cursorPosition() const = 0;
    [[nodiscard]] virtual qint64 selectionStart() const = 0;
    [[nodiscard]] virtual qint64 selectionEnd() const = 0;
    [[nodiscard]] virtual bool presenting() const = 0;
    virtual void setPresenting(bool presenting) = 0;

    Q_INVOKABLE virtual void select(qint64 start, qint64 end) = 0;
    // `edits` (by position in the text before them, apart) as one undo step,
    // then [selectStart, selectEnd) of the text after them selected.
    virtual bool edit(const QList<Edit> &edits, qint64 selectStart, qint64 selectEnd) = 0;
    // Back to typing in it.
    Q_INVOKABLE virtual void focus() = 0;

signals:
    void documentChanged();
    void selectionChanged();
    void presentingChanged();
    // SDK 1.7: Escape pressed in it with nothing of Kode's to leave (extra carets, a suggestion).
    void escapePressed();
};

} // namespace kode::sdk
