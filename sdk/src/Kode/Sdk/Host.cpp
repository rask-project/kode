#include "Host.h"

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

Host *Host::instance() noexcept
{
    return current().data();
}

} // namespace kode::sdk
