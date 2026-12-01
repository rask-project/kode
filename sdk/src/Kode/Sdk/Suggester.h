#pragma once

#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::sdk
{

// Suggestions after the caret as one types (a manifest's "suggesters"): a
// plugin's C++ type deriving from it, made once by Kode. Kode asks request()
// when typing pauses at a caret (no selection) and shows what answer() gives
// after it, faint: Tab takes it, ⇧Tab its first line, ⌥→ a word; typing what
// it shows keeps the rest, any other move dismisses it.
class KODE_SDK_EXPORT Suggester : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("A plugin's suggester derives from it, in C++.")
public:
    explicit Suggester(QObject *parent = nullptr);

    // A suggestion for the caret at `position` of `document` (`asked`: by the
    // user, else typing paused); answer(ticket, …) when known, never from here.
    virtual void request(qint64 ticket, kode::sdk::DocumentRef *document, qint64 position, bool asked) = 0;
    // `ticket`'s answer is no longer wanted: the caret moved, the text changed.
    virtual void cancel(qint64 ticket);
    // `text` of a suggestion shown at `position` went into `document`.
    virtual void accepted(kode::sdk::DocumentRef *document, qint64 position, const QString &text);

    // What to show for `ticket` (empty: nothing); one dropped once cancelled.
    Q_INVOKABLE void answer(qint64 ticket, const QString &text);

signals:
    void answered(qint64 ticket, const QString &text);
};

} // namespace kode::sdk
