#pragma once

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode
{

// The modifier keys held alone for a moment (no other key, no click), as Safari shows its tabs'
// numbers while ⌘ is held: the page buttons show their shortcuts' numbers. 0 while none.
class HeldModifiers : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(qint32 modifiers READ modifiers NOTIFY modifiersChanged)
public:
    explicit HeldModifiers(QObject *parent = nullptr);

    [[nodiscard]] qint32 modifiers() const noexcept { return m_modifiers; }

signals:
    void modifiersChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void hold(qint32 modifiers);
    void release();

    QTimer m_delay;
    qint32 m_modifiers{0};
    qint32 m_pending{0};
};

} // namespace kode
