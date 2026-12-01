#pragma once

#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

// What an EditorView shows after its caret as one types (its `suggester`):
// a plugin's suggester (sdk::Suggester), through Plugins.
class InlineSuggester : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("From Plugins.suggesterFor().")
public:
    using QObject::QObject;

    // A suggestion for the caret at `position` (`asked`: by the user, else
    // typing paused), answered by suggested() with the ticket returned.
    virtual qint64 request(qint64 position, bool asked) = 0;
    // `ticket`'s answer is no longer wanted.
    virtual void cancel(qint64 ticket) = 0;
    // `text` of the suggestion shown at `position` went into the text.
    virtual void accepted(qint64 position, const QString &text) = 0;

signals:
    void suggested(qint64 ticket, const QString &text);
};

} // namespace kode
