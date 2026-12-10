#include "Host.h"

#include "Notification.h"
#include "Workspace.h"

#include <QPointer>

namespace kode::sdk
{

namespace
{

QPointer<Host> &current()
{
    static QPointer<Host> host;
    return host;
}

} // namespace

Host::Host(QObject *parent) : QObject{parent}
{
    current() = this;
    m_workspace = std::make_unique<Workspace>(*this);
}

Host::~Host()
{
    m_workspace.reset();
    if (current() == this) {
        current() = nullptr;
    }
}

void Host::findFiles(
    const QUrl & /*folder*/,
    const QString & /*query*/,
    qint32 /*limit*/,
    const QObject * /*context*/,
    const std::function<void(QList<QUrl>)> &done
)
{
    done({});
}

Host *Host::instance() noexcept
{
    return current().data();
}

Notification *Host::notification() const
{
    return m_notifications.isEmpty() ? nullptr : m_notifications.constLast();
}

void Host::post(Notification &notification)
{
    const Notification *const shown{this->notification()};
    m_notifications.removeOne(&notification);
    if (notification.isActive()) {
        m_notifications.append(&notification);
    }
    if (shown != this->notification() || shown == &notification) {
        emit notificationChanged();
    }
}

void Host::withdraw(Notification &notification)
{
    const bool shown{this->notification() == &notification};
    m_notifications.removeOne(&notification);
    if (shown) {
        emit notificationChanged();
    }
}

QList<Problem> Host::problems(quint64 /*id*/) const
{
    return {};
}

} // namespace kode::sdk
