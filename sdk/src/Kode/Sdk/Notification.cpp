#include "Notification.h"

#include "Host.h"

namespace kode::sdk
{

Notification::Notification(QObject *parent) : QObject{parent} {}

Notification::~Notification()
{
    if (Host *const host{Host::instance()}; host != nullptr) {
        host->withdraw(*this);
    }
}

void Notification::setText(const QString &text)
{
    if (m_text != text) {
        m_text = text;
        update();
    }
}

void Notification::setBusy(bool busy)
{
    setFlag(Busy, busy);
}

void Notification::setProgress(double progress)
{
    if (!qFuzzyCompare(m_progress, progress)) {
        m_progress = progress;
        update();
    }
}

void Notification::setActive(bool active)
{
    setFlag(Active, active);
}

void Notification::setFlag(quint64 flag, bool on)
{
    if (((m_flags & flag) != 0U) != on) {
        m_flags = on ? (m_flags | flag) : (m_flags & ~flag);
        update();
    }
}

void Notification::update()
{
    emit changed();
    if (Host *const host{Host::instance()}; host != nullptr) {
        host->post(*this);
    }
}

} // namespace kode::sdk
