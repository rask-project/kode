#include "SshKey.h"

#include "Hosts.h"
#include "Ssh.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>

#include <algorithm>
#include <array>

namespace kode::remote
{

SshKey::SshKey(QObject *parent) : QObject(parent)
{
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, &QProcess::finished, this, &SshKey::finished);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finished(-1, QProcess::CrashExit);
        }
    });
}

SshKey::~SshKey()
{
    m_process.disconnect(this);
    m_process.kill();
    m_process.waitForFinished(1000);
}

void SshKey::setDestination(const QString &destination)
{
    if (destination == m_destination) {
        return;
    }
    // The step under way is for the other host: its end is ignored.
    m_step = static_cast<qint64>(Step::None);
    m_process.kill();
    m_process.waitForFinished(1000);
    m_destination = destination;
    emit destinationChanged();
    set(State::Unknown, {});
}

QString SshKey::key() const
{
    if (m_keys.contains(m_key)) {
        return m_key;
    }
    return m_keys.isEmpty() ? QString{} : m_keys.first();
}

void SshKey::setKey(const QString &key)
{
    if (key == m_key) {
        return;
    }
    m_key = key;
    emit keysChanged();
    // A check under way is of the key before: its answer would be told of this one.
    if (static_cast<Step>(m_step) == Step::Checking) {
        m_step = static_cast<qint64>(Step::None);
        m_process.kill();
        m_process.waitForFinished(1000);
    }
    if (m_process.state() == QProcess::NotRunning) {
        check();
    }
}

void SshKey::readKeys()
{
    // ssh's own first, then by name.
    constexpr std::array preferred{"id_ed25519", "id_ecdsa", "id_rsa"};
    const QDir folder{QDir::home().filePath(QStringLiteral(".ssh"))};
    QStringList keys;
    std::ranges::for_each(preferred, [&](const char *name) {
        const QString path{folder.filePath(QLatin1StringView{name})};
        if (QFile::exists(path) && QFile::exists(path + QStringLiteral(".pub"))) {
            keys.append(path);
        }
    });
    const QStringList publicKeys{folder.entryList({QStringLiteral("*.pub")}, QDir::Files, QDir::Name)};
    std::ranges::for_each(publicKeys, [&](const QString &name) {
        const QString path{folder.filePath(name.chopped(4))};
        if (QFile::exists(path) && !keys.contains(path)) {
            keys.append(path);
        }
    });
    if (keys != m_keys) {
        m_keys = keys;
        emit keysChanged();
    }
}

void SshKey::check()
{
    if (m_destination.isEmpty() || m_process.state() != QProcess::NotRunning) {
        return;
    }
    readKeys();
    if (key().isEmpty()) {
        set(State::NoKey, tr("This Mac has no key yet: Install Key makes one and adds it on the host."));
        return;
    }
    set(State::Checking, tr("Checking…"));
    run(Step::Checking, QStringLiteral("/usr/bin/ssh"), ssh::keyCheckArguments(m_destination, key()));
}

void SshKey::install()
{
    if (m_destination.isEmpty() || m_process.state() != QProcess::NotRunning) {
        return;
    }
    readKeys();
    if (!key().isEmpty()) {
        copy();
        return;
    }
    set(State::Installing, tr("Making a key for this Mac…"));
    QDir{}.mkpath(QDir::home().filePath(QStringLiteral(".ssh")));
    QFile::setPermissions(
        QDir::home().filePath(QStringLiteral(".ssh")),
        QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
    );
    run(Step::Generating,
        QStringLiteral("/usr/bin/ssh-keygen"),
        {QStringLiteral("-q"),
         QStringLiteral("-t"),
         QStringLiteral("ed25519"),
         QStringLiteral("-N"),
         QString{},
         QStringLiteral("-C"),
         QStringLiteral("kode@") + QHostInfo::localHostName(),
         QStringLiteral("-f"),
         QDir::home().filePath(QStringLiteral(".ssh/id_ed25519"))});
}

void SshKey::copy()
{
    QFile file{key() + QStringLiteral(".pub")};
    if (!file.open(QIODevice::ReadOnly)) {
        set(State::NoKey, tr("The public key could not be read: %1").arg(file.errorString()));
        return;
    }
    const QByteArray publicKey{file.readAll().trimmed()};
    set(State::Installing, tr("Adding %1 on “%2”…").arg(QFileInfo{file}.fileName(), m_destination));
    const Setup setup{Hosts::shared().setup(m_destination)};
    m_process.setProcessEnvironment(setup.environment);
    run(Step::Copying,
        setup.ssh,
        ssh::arguments(m_destination, setup.controlFolder, ssh::keyInstallCommand(), setup.identity));
    m_process.write(publicKey + '\n');
    m_process.closeWriteChannel();
}

void SshKey::run(Step step, const QString &program, const QStringList &arguments)
{
    m_step = static_cast<qint64>(step);
    m_process.start(program, arguments);
}

void SshKey::finished(qint32 exitCode, QProcess::ExitStatus status)
{
    const auto step{static_cast<Step>(m_step)};
    m_step = static_cast<qint64>(Step::None);
    const bool ok{status == QProcess::NormalExit && exitCode == 0};
    const QString output{QString::fromLocal8Bit(m_process.readAll()).trimmed()};
    m_process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    switch (step) {
    case Step::Generating:
        if (ok) {
            readKeys();
            copy();
        } else {
            set(State::NoKey, tr("ssh-keygen failed: %1").arg(ssh::failureReason(output)));
        }
        return;
    case Step::Copying:
        if (ok) {
            set(State::Checking, tr("Checking…"));
            run(Step::Verifying, QStringLiteral("/usr/bin/ssh"), ssh::keyCheckArguments(m_destination, key()));
        } else {
            set(State::NoKey, failedCopy(ssh::failureReason(output)));
        }
        return;
    case Step::Checking:
    case Step::Verifying:
        checked(step, ok);
        return;
    case Step::None:
        return;
    }
}

QString SshKey::failedCopy(const QString &reason) const
{
    if (reason.startsWith(QLatin1String("Permission denied"))) {
        return tr("The key was not added: “%1” did not take the password.").arg(m_destination);
    }
    return reason.isEmpty() ? tr("The key could not be added.") : tr("The key could not be added: %1").arg(reason);
}

void SshKey::checked(Step step, bool ok)
{
    const QString name{QFileInfo{key()}.fileName()};
    if (!ok) {
        set(State::NoKey,
            step == Step::Verifying
                ? tr("“%1” still asks for a password: its sshd may not take keys, or %2 has a passphrase.")
                      .arg(m_destination, name)
                : tr("Asks for a password: Install Key adds %1 on the host.").arg(name));
        return;
    }
    set(State::Works, tr("Signs in with %1: no password asked.").arg(name));
    if (step == Step::Verifying) {
        emit installed(key());
    }
}

void SshKey::set(State state, const QString &message)
{
    m_state = static_cast<qint64>(state);
    m_message = message;
    emit stateChanged();
}

} // namespace kode::remote
