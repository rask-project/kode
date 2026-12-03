#pragma once

#include "TextDocument.h"

#include <QList>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

// A file's conflicts resolved in three panes (MergeView.qml; docs/GIT.md,
// "The merge editor"), from its text with conflict markers: incoming and
// current read-only, each conflict's lines facing the other side's (blank
// lines added), an Accept action above each; the result under them, editable,
// the markers where nothing is taken yet. Each conflict's state is read from
// its text in the result, so undo and edits by hand count too.
class Merge : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("A merge is a document's.")
    Q_PROPERTY(kode::TextDocument *incoming READ incoming CONSTANT)
    Q_PROPERTY(kode::TextDocument *current READ current CONSTANT)
    Q_PROPERTY(kode::TextDocument *base READ base CONSTANT)
    Q_PROPERTY(kode::TextDocument *result READ result CONSTANT)
    Q_PROPERTY(QUrl file READ file NOTIFY changed)
    // The markers had the common ancestor's lines (diff3).
    Q_PROPERTY(bool hasBase READ hasBase NOTIFY changed)
    // The incoming and current sides' names, from the markers ("feature", "HEAD").
    Q_PROPERTY(QString incomingName READ incomingName NOTIFY changed)
    Q_PROPERTY(QString currentName READ currentName NOTIFY changed)
    Q_PROPERTY(qint32 count READ count NOTIFY changed)
    // Conflicts still as markers in the result.
    Q_PROPERTY(qint32 remaining READ remaining NOTIFY statesChanged)
public:
    // What a conflict's text in the result is.
    enum State : quint8 {
        Unresolved,
        CurrentTaken,
        IncomingTaken,
        // Current's lines, then incoming's.
        BothTaken,
        // Incoming's lines, then current's.
        BothSwapped,
        Edited,
    };
    Q_ENUM(State)
    // What toggle() and acceptAll() take, as flags.
    static constexpr quint32 Current{1U};
    static constexpr quint32 Incoming{2U};

    explicit Merge(QObject *parent = nullptr);

    [[nodiscard]] TextDocument *incoming() noexcept { return &m_incoming; }
    [[nodiscard]] TextDocument *current() noexcept { return &m_current; }
    [[nodiscard]] TextDocument *base() noexcept { return &m_base; }
    [[nodiscard]] TextDocument *result() noexcept { return &m_result; }
    [[nodiscard]] QUrl file() const { return m_file; }
    [[nodiscard]] bool hasBase() const noexcept { return m_hasBase != 0U; }
    [[nodiscard]] QString incomingName() const { return m_incomingName; }
    [[nodiscard]] QString currentName() const { return m_currentName; }
    [[nodiscard]] qint32 count() const noexcept { return static_cast<qint32>(m_conflicts.size()); }
    [[nodiscard]] qint32 remaining() const noexcept { return m_remaining; }

    // `text` of `file`, its conflicts read from the markers.
    void setText(const QUrl &file, const QString &text);
    [[nodiscard]] State state(qint32 conflict) const;
    // Conflict `conflict`'s side (Current, Incoming) taken or left: both taken in order, none the markers again.
    Q_INVOKABLE void toggle(qint32 conflict, quint32 side);
    // Every conflict as `sides` (0: the markers again, Current, Incoming, both).
    Q_INVOKABLE void acceptAll(quint32 sides);
    // The conflict after (or before) the result's `line`, round the end; -1: none.
    Q_INVOKABLE [[nodiscard]] qint32 conflictFrom(qint32 line, bool forward) const;
    // Where conflict `conflict` starts in the result and in the panes above.
    Q_INVOKABLE [[nodiscard]] qint32 resultLine(qint32 conflict) const;
    Q_INVOKABLE [[nodiscard]] qint32 paneLine(qint32 conflict) const;
    // Complete Merge: the result given back (completed()).
    Q_INVOKABLE void complete();

signals:
    void changed();
    void statesChanged();
    void completed(const QUrl &file, const QString &text);

private:
    struct Conflict {
        QStringList current;
        QStringList incoming;
        QStringList base;
        // Its lines in the file, markers included.
        QStringList markers;
        // Its characters in the result [start, end): whole lines.
        qsizetype start{0};
        qsizetype end{0};
        // Its first line in the panes above and their lines (the longest side's).
        qsizetype paneLine{0};
        qsizetype paneLines{0};
    };

    void resultReplaced(qsizetype position, const QString &removed, const QString &inserted);
    void actionActivated(quint32 side, qsizetype line, const QString &key);
    void setResultText(qint32 conflict, const QStringList &lines);
    // Each document's bands and actions, as they are drawn.
    struct Looks;
    void decorate();
    void addLooks(Looks &looks, qint32 at, State state) const;
    [[nodiscard]] QStringList resultLines(const Conflict &conflict) const;
    [[nodiscard]] qint32 conflictWithPaneLine(qsizetype line) const;

    TextDocument m_incoming;
    TextDocument m_current;
    TextDocument m_base;
    TextDocument m_result;
    QList<Conflict> m_conflicts;
    QUrl m_file;
    QString m_incomingName;
    QString m_currentName;
    // The states as last told (statesChanged() only when they change).
    QList<State> m_states;
    qint32 m_remaining{0};
    quint32 m_hasBase{0U};
};

} // namespace kode
