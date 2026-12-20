#include "HeldModifiers.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>

namespace kode
{

namespace
{

constexpr qint32 holdDelay{500};

bool isModifierKey(qint32 key) noexcept
{
    return key == Qt::Key_Control || key == Qt::Key_Meta || key == Qt::Key_Alt || key == Qt::Key_Shift ||
           key == Qt::Key_CapsLock;
}

qint32 currentModifiers()
{
    return static_cast<qint32>((QGuiApplication::queryKeyboardModifiers() & ~Qt::KeypadModifier).toInt());
}

} // namespace

HeldModifiers::HeldModifiers(QObject *parent) : QObject(parent)
{
    m_delay.setSingleShot(true);
    m_delay.setInterval(holdDelay);
    connect(&m_delay, &QTimer::timeout, this, [this] {
        m_modifiers = m_pending;
        emit modifiersChanged();
    });
    QCoreApplication::instance()->installEventFilter(this);
}

bool HeldModifiers::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::ShortcutOverride:
    case QEvent::KeyRelease:
        if (isModifierKey(static_cast<const QKeyEvent *>(event)->key())) {
            hold(currentModifiers());
        } else if (event->type() != QEvent::KeyRelease) {
            release();
        }
        break;
    case QEvent::MouseButtonPress:
        release();
        break;
    case QEvent::ApplicationDeactivate:
        // Keys released elsewhere are not seen.
        release();
        m_pending = 0;
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

void HeldModifiers::hold(qint32 modifiers)
{
    if (modifiers == m_pending) {
        return;
    }
    release();
    m_pending = modifiers;
    if (modifiers != 0) {
        m_delay.start();
    }
}

// Until the modifiers change again: a key or a click used them.
void HeldModifiers::release()
{
    m_delay.stop();
    if (m_modifiers == 0) {
        return;
    }
    m_modifiers = 0;
    emit modifiersChanged();
}

} // namespace kode
