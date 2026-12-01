#pragma once

#include <Kode/Sdk/kodesdk_export.h>

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>
#include <utility>

namespace kode::sdk
{

struct HttpRequest {
    QUrl url;
    QByteArray method{"GET"};
    QList<std::pair<QByteArray, QByteArray>> headers;
    QByteArray body;
    // Seconds without an answer before it fails; 0: the system's.
    double timeout{0};
};

// One request's answer, as it arrives (docs/PLUGINS.md, `Http`): the status
// and headers once (responded()), the body in pieces (readyRead()), then
// finished() — `error` empty unless the request itself failed (an HTTP error
// is a status). Destroying it cancels the request.
class KODE_SDK_EXPORT HttpReply : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("From Http.request().")
    Q_PROPERTY(qint32 status READ status NOTIFY responded)
    Q_PROPERTY(QVariantMap headers READ headers NOTIFY responded)
    Q_PROPERTY(bool finished READ isFinished NOTIFY finished)
    Q_PROPERTY(QString error READ error NOTIFY finished)
public:
    explicit HttpReply(const HttpRequest &request, QObject *parent = nullptr);
    ~HttpReply() override;
    HttpReply(const HttpReply &) = delete;
    HttpReply &operator=(const HttpReply &) = delete;
    HttpReply(HttpReply &&) = delete;
    HttpReply &operator=(HttpReply &&) = delete;

    [[nodiscard]] qint32 status() const noexcept { return m_status; }
    // Lowercase names.
    [[nodiscard]] QVariantMap headers() const { return m_headers; }
    [[nodiscard]] bool isFinished() const noexcept { return m_finished != 0; }
    [[nodiscard]] QString error() const { return m_error; }

    // What arrived and was not read yet.
    [[nodiscard]] QByteArray readAll();
    [[nodiscard]] bool canReadLine() const;
    // The next line, without its line break; empty when none is whole yet.
    [[nodiscard]] QByteArray readLine();

    // QML: as readAll() and readLine(), as UTF-8 text.
    Q_INVOKABLE QString text();
    Q_INVOKABLE QString line();
    Q_INVOKABLE bool hasLine() const { return canReadLine(); }
    // Cancels it: finished() with an error.
    Q_INVOKABLE void abort();

signals:
    void responded();
    void readyRead();
    void finished();

private:
    friend struct HttpReplyEvents;
    struct Private;

    std::unique_ptr<Private> d;
    QByteArray m_buffer;
    QVariantMap m_headers;
    QString m_error;
    qint32 m_status{0};
    qint32 m_finished{0};
};

// HTTP and HTTPS through the system (NSURLSession): its proxies,
// certificates and TLS, which Kode's Qt has not. Plain HTTP only to local
// hosts (an IP address, a name without dots, .local), as macOS allows.
class KODE_SDK_EXPORT Http : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit Http(QObject *parent = nullptr);

    [[nodiscard]] static std::unique_ptr<HttpReply> send(const HttpRequest &request);
    // options: {url, method, headers: {name: value}, body (text or ArrayBuffer), timeout (s)};
    // the reply belongs to QML: keep it in a property while it runs.
    Q_INVOKABLE kode::sdk::HttpReply *request(const QVariantMap &options);
};

} // namespace kode::sdk
