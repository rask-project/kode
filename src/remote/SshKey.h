#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::remote
{

// Signing in to a host with one of this Mac's keys instead of a password,
// as ssh-copy-id does: `keys` lists ~/.ssh's (a private key beside its .pub),
// `key` is the one chosen (the first of ed25519, ecdsa, rsa until then);
// check() tells whether the host takes it; install() makes one when there is
// none (~/.ssh/id_ed25519, no passphrase), adds its public key to the host's
// ~/.ssh/authorized_keys (ssh asks for the password through Kode, unless
// the host's connection is open), then checks again.
class SshKey : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString destination READ destination WRITE setDestination NOTIFY destinationChanged)
    // Private keys' paths.
    Q_PROPERTY(QStringList keys READ keys NOTIFY keysChanged)
    // The private key's path: the one set when it is in `keys`, else the default.
    Q_PROPERTY(QString key READ key WRITE setKey NOTIFY keysChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    // What the last step found, for the user.
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
public:
    enum class State : quint8 {
        Unknown,
        Checking,
        Installing,
        // The host takes the key: no password asked.
        Works,
        // It asks for a password (or the check could not reach it).
        NoKey,
    };
    Q_ENUM(State)

    explicit SshKey(QObject *parent = nullptr);
    ~SshKey() override;
    Q_DISABLE_COPY_MOVE(SshKey)

    [[nodiscard]] QString destination() const { return m_destination; }
    void setDestination(const QString &destination);
    [[nodiscard]] QStringList keys() const { return m_keys; }
    [[nodiscard]] QString key() const;
    void setKey(const QString &key);
    [[nodiscard]] State state() const noexcept { return static_cast<State>(m_state); }
    [[nodiscard]] QString message() const { return m_message; }

    Q_INVOKABLE void check();
    Q_INVOKABLE void install();

signals:
    void destinationChanged();
    void keysChanged();
    void stateChanged();
    // `key` now signs in to the host.
    void installed(const QString &key);

private:
    enum class Step : quint8 {
        None,
        Generating,
        Copying,
        Checking,
        // Checking the key just added.
        Verifying,
    };

    void run(Step step, const QString &program, const QStringList &arguments);
    void finished(qint32 exitCode, QProcess::ExitStatus status);
    void copy();
    void checked(Step step, bool ok);
    [[nodiscard]] QString failedCopy(const QString &reason) const;
    void set(State state, const QString &message);
    void readKeys();

    QProcess m_process;
    QStringList m_keys;
    QString m_destination;
    QString m_key;
    QString m_message;
    // A State and a Step, as whole words: no padding.
    qint64 m_state{0};
    qint64 m_step{0};
};

} // namespace kode::remote
