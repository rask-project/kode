#pragma once

#include <QColor>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

class QJSEngine;
class QQmlEngine;

namespace kode
{

// The sidebar's files as a plugin decorates them (git's status): a letter
// and a color by file, dimmed ones (ignored), and the folders above a
// decorated file with a dot in its color. Each folder's set replaces the
// last; the tree's rows ask for theirs (at()) again when `revision` moves.
class FileDecorations : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(qint64 revision READ revision NOTIFY changed)
public:
    static constexpr quint64 Dimmed{1U};

    struct File {
        // Under the folder, '/' between its parts.
        QString path;
        QString letter;
        QColor color;
        quint64 flags{0U};
    };

    // No default argument: QML would make its own with a default constructor, not create().
    explicit FileDecorations(QObject *parent);

    // The QML singleton is this one (as Hosts').
    [[nodiscard]] static FileDecorations &shared();
    [[nodiscard]] static FileDecorations *create(QQmlEngine *qmlEngine, QJSEngine *jsEngine);

    // `folder`'s decorations (empty: none), the earlier ones first for the folders' dots.
    void set(const QUrl &folder, const QList<File> &files);
    // {letter, color, dimmed, folder}; empty: none.
    Q_INVOKABLE [[nodiscard]] QVariantMap at(const QUrl &url) const;
    [[nodiscard]] qint64 revision() const noexcept { return m_revision; }

signals:
    void changed();

private:
    struct Entry {
        QString letter;
        QColor color;
        quint64 flags{0U};
        // A folder above decorated files: its count of them, by each folder's set.
        qint64 under{0};
    };

    // Each folder's set, by URL without a trailing '/'.
    QHash<QString, QList<File>> m_sets;
    QHash<QString, Entry> m_entries;
    qint64 m_revision{0};

    void rebuild();
};

} // namespace kode
