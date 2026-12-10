#pragma once

#include "Host.h"

#include <QHash>
#include <QJSEngine>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::remote
{

// Every host Kode reaches over SSH, one each (shared by every window), and
// ssh's prompts: kode-askpass asks through a socket of the user's only,
// with a token set for the ssh processes Kode starts; promptRequested()
// lets the app show it, answer() answers. One prompt at a time: the next
// is asked once the one shown is answered.
class Hosts : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Each host's private key (destination → path), bound to Preferences.
    Q_PROPERTY(QVariantMap identities READ identities WRITE setIdentities NOTIFY identitiesChanged)
public:
    enum class Prompt : quint8 {
        // A password, passphrase, code: a secure field.
        Secret,
        Text,
        // A question (an unknown host key): yes or no.
        Confirm,
    };
    Q_ENUM(Prompt)

    // The app's (QML's singleton too); others only in tests. No default
    // argument: QML would make its own with a default constructor, not create().
    explicit Hosts(QObject *parent);
    ~Hosts() override;
    Q_DISABLE_COPY_MOVE(Hosts)

    [[nodiscard]] static Hosts &shared();
    [[nodiscard]] static Hosts *create(QQmlEngine *qmlEngine, QJSEngine *jsEngine);

    // The host `destination` names, made on first use.
    Q_INVOKABLE kode::remote::Host *host(const QString &destination);
    // Made with `setup` when it is new (tests: a stand-in ssh).
    [[nodiscard]] Host *host(const QString &destination, Setup setup);
    // The host of an ssh:// URL; none for another URL.
    Q_INVOKABLE [[nodiscard]] kode::remote::Host *forUrl(const QUrl &url);
    // The hosts named in ~/.ssh/config.
    Q_INVOKABLE [[nodiscard]] static QStringList configuredHosts();
    Q_INVOKABLE void answer(qint32 id, bool accepted, const QString &value);
    [[nodiscard]] QVariantMap identities() const { return m_identities; }
    void setIdentities(const QVariantMap &identities);
    // A terminal's login shell in an ssh:// folder, through its host's master connection (sh's command line); empty
    // for another URL.
    [[nodiscard]] QString loginShellCommand(const QUrl &folder) const;
    // What a host's ssh runs with: the askpass environment, the folders.
    [[nodiscard]] Setup setup(const QString &destination) const;
    // A program's prompts through kode-askpass (ssh's and git's: a push's
    // password, a key's passphrase); `host` the destination shown, empty for
    // a plugin's program.
    void addAskpass(QProcessEnvironment &environment, const QString &host) const;

signals:
    void identitiesChanged();
    void promptRequested(qint32 id, const QString &host, const QString &text, kode::remote::Hosts::Prompt kind);

private:
    void listen();
    void read(QLocalSocket *socket);
    void ask(QLocalSocket *socket, QByteArrayView payload);

    struct Pending {
        QPointer<QLocalSocket> socket;
        QString host;
        QString text;
        qint64 id{0};
        // A Prompt.
        qint64 kind{0};
    };

    void showNext();
    // A prompt whose ssh went (killed, timed out) is not asked.
    void forget(const QLocalSocket *socket);

    QLocalServer m_askpass;
    // Owned as children.
    QHash<QString, QPointer<Host>> m_hosts;
    // The prompts waiting for an answer, the one shown first.
    QList<Pending> m_prompts;
    QVariantMap m_identities;
    QByteArray m_token;
    qint64 m_nextPrompt{1};
};

} // namespace kode::remote
