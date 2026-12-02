#pragma once

#include <Kode/Sdk/Process.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QByteArray>
#include <QHash>
#include <QJSValue>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QPointer>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

#include <expected>
#include <functional>

namespace kode::sdk
{

// JSON-RPC 2.0 over a Process' stdin and stdout (docs/PLUGINS.md, `JsonRpc`;
// SDK 1.5), framed by Content-Length headers (LSP) or one message a line
// (ACP). It reads the process' whole stdout. Requests answered by callback;
// the other side's requests are the plugin's to answer (respond()); those
// waiting fail when the program ends.
class KODE_SDK_EXPORT JsonRpc : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(kode::sdk::Process *process READ process WRITE setProcess NOTIFY processChanged)
    Q_PROPERTY(Framing framing READ framing WRITE setFraming NOTIFY framingChanged)
public:
    enum Framing : quint8 {
        ContentLength,
        Lines,
    };
    Q_ENUM(Framing)

    struct Error {
        QString message;
        QJsonValue data;
        qint64 code{0};
    };
    using Answer = std::function<void(std::expected<QJsonValue, Error>)>;

    explicit JsonRpc(QObject *parent = nullptr);
    ~JsonRpc() override;
    JsonRpc(const JsonRpc &) = delete;
    JsonRpc &operator=(const JsonRpc &) = delete;
    JsonRpc(JsonRpc &&) = delete;
    JsonRpc &operator=(JsonRpc &&) = delete;

    [[nodiscard]] Process *process() const { return m_process; }
    void setProcess(Process *process);
    [[nodiscard]] Framing framing() const noexcept { return (m_flags & LinesFraming) != 0U ? Lines : ContentLength; }
    void setFraming(Framing framing);

    // `answer` on the GUI thread, unless `context` went first.
    void request(const QString &method, const QJsonValue &params, const QObject *context, Answer answer);
    void notify(const QString &method, const QJsonValue &params);
    void respond(const QJsonValue &id, const QJsonValue &result);
    void respondError(const QJsonValue &id, qint64 code, const QString &message);

    // QML: callback(error, result) — error null, or {code, message, data}.
    Q_INVOKABLE void request(const QString &method, const QJSValue &params, const QJSValue &callback);
    Q_INVOKABLE void notify(const QString &method, const QJSValue &params);
    Q_INVOKABLE void respond(const QVariant &id, const QJSValue &result);
    Q_INVOKABLE void respondError(const QVariant &id, qint32 code, const QString &message);

signals:
    void processChanged();
    void framingChanged();
    // From the other side.
    void notified(const QString &method, const QVariant &params);
    void requested(const QVariant &id, const QString &method, const QVariant &params);

private:
    static constexpr quint64 LinesFraming{1U};

    struct Pending {
        // This one when the caller gave none.
        QPointer<const QObject> context;
        Answer answer;
    };

    void read();
    // A whole message from the buffer; empty: none yet.
    [[nodiscard]] QByteArray nextMessage();
    void received(const QByteArray &bytes);
    void send(const QJsonObject &message);
    void failPending();

    QPointer<Process> m_process;
    QHash<qint64, Pending> m_pending;
    QByteArray m_buffer;
    qint64 m_nextId{1};
    quint64 m_flags{0};
};

} // namespace kode::sdk
