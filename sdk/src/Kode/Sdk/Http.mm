#include "Http.h"

#include <QCoreApplication>
#include <QPointer>
#include <QQmlEngine>

#import <Foundation/Foundation.h>

namespace kode::sdk
{

struct HttpReply::Private {
    NSURLSession *session{nil};
    NSURLSessionDataTask *task{nil};
};

// The session delegate's way into a reply, on the reply's thread.
struct HttpReplyEvents {
    static void responded(HttpReply &reply, qint32 status, QVariantMap headers)
    {
        reply.m_status = status;
        reply.m_headers = std::move(headers);
        emit reply.responded();
    }

    static void received(HttpReply &reply, const QByteArray &bytes)
    {
        reply.m_buffer.append(bytes);
        emit reply.readyRead();
    }

    static void completed(HttpReply &reply, const QString &error)
    {
        reply.m_error = error;
        reply.m_finished = 1;
        [reply.d->session finishTasksAndInvalidate];
        reply.d->session = nil;
        reply.d->task = nil;
        emit reply.finished();
    }
};

namespace
{

// Runs `event` on the reply's thread, in order, unless the reply is gone by then.
template <typename Event> void post(const QPointer<HttpReply> &reply, Event event)
{
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [reply, event = std::move(event)] {
            if (!reply.isNull()) {
                event(*reply);
            }
        },
        Qt::QueuedConnection
    );
}

} // namespace

} // namespace kode::sdk

@interface KodeHttpDelegate : NSObject <NSURLSessionDataDelegate>
- (instancetype)initWithReply:(kode::sdk::HttpReply *)reply;
@end

@implementation KodeHttpDelegate {
    QPointer<kode::sdk::HttpReply> _reply;
}

- (instancetype)initWithReply:(kode::sdk::HttpReply *)reply
{
    self = [super init];
    if (self != nil) {
        _reply = reply;
    }
    return self;
}

// On the session's own queue: only copies go to the reply's thread.
- (void)URLSession:(NSURLSession *)session
              dataTask:(NSURLSessionDataTask *)task
    didReceiveResponse:(NSURLResponse *)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler
{
    if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
        NSHTTPURLResponse *const http{static_cast<NSHTTPURLResponse *>(response)};
        QVariantMap headers;
        NSDictionary *const fields{http.allHeaderFields};
        for (id name in fields) {
            headers.insert(
                QString::fromNSString([name description]).toLower(),
                QString::fromNSString([fields[name] description])
            );
        }
        kode::sdk::post(_reply, [status = static_cast<qint64>(http.statusCode), headers](kode::sdk::HttpReply &reply) {
            kode::sdk::HttpReplyEvents::responded(reply, static_cast<qint32>(status), headers);
        });
    }
    completionHandler(NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task didReceiveData:(NSData *)data
{
    kode::sdk::post(_reply, [bytes = QByteArray::fromNSData(data)](kode::sdk::HttpReply &reply) {
        kode::sdk::HttpReplyEvents::received(reply, bytes);
    });
}

- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error
{
    kode::sdk::post(
        _reply,
        [message = error != nil ? QString::fromNSString(error.localizedDescription)
                                : QString{}](kode::sdk::HttpReply &reply) {
            kode::sdk::HttpReplyEvents::completed(reply, message);
        }
    );
}
@end

namespace kode::sdk
{

namespace
{

NSURLRequest *urlRequest(const HttpRequest &request)
{
    NSMutableURLRequest *const made{[NSMutableURLRequest requestWithURL:request.url.toNSURL()]};
    made.HTTPMethod = QString::fromLatin1(request.method).toNSString();
    for (const auto &[name, value] : request.headers) {
        [made setValue:QString::fromLatin1(value).toNSString()
            forHTTPHeaderField:QString::fromLatin1(name).toNSString()];
    }
    if (!request.body.isEmpty()) {
        made.HTTPBody = request.body.toNSData();
    }
    if (request.timeout > 0) {
        made.timeoutInterval = request.timeout;
    }
    return made;
}

} // namespace

HttpReply::HttpReply(const HttpRequest &request, QObject *parent) : QObject{parent}, d{std::make_unique<Private>()}
{
    // Its callbacks on a serial queue of the session's own (nil), forwarded to this thread.
    d->session = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.defaultSessionConfiguration
                                               delegate:[[KodeHttpDelegate alloc] initWithReply:this]
                                          delegateQueue:nil];
    d->task = [d->session dataTaskWithRequest:urlRequest(request)];
    [d->task resume];
}

HttpReply::~HttpReply()
{
    // The session keeps its delegate until invalidated.
    [d->session invalidateAndCancel];
}

QByteArray HttpReply::readAll()
{
    return std::exchange(m_buffer, {});
}

bool HttpReply::canReadLine() const
{
    return m_buffer.contains('\n');
}

QByteArray HttpReply::readLine()
{
    const qsizetype end{m_buffer.indexOf('\n')};
    if (end < 0) {
        return {};
    }
    QByteArray line{m_buffer.first(end)};
    m_buffer.remove(0, end + 1);
    if (line.endsWith('\r')) {
        line.chop(1);
    }
    return line;
}

QString HttpReply::text()
{
    return QString::fromUtf8(readAll());
}

QString HttpReply::line()
{
    return QString::fromUtf8(readLine());
}

void HttpReply::abort()
{
    [d->task cancel];
}

Http::Http(QObject *parent) : QObject{parent} {}

std::unique_ptr<HttpReply> Http::send(const HttpRequest &request)
{
    return std::make_unique<HttpReply>(request);
}

HttpReply *Http::request(const QVariantMap &options)
{
    HttpRequest request{
        .url = options.value(QStringLiteral("url")).toUrl(),
        .method = options.value(QStringLiteral("method"), QStringLiteral("GET")).toString().toLatin1(),
        .headers = {},
        .body = options.value(QStringLiteral("body")).toByteArray(),
        .timeout = options.value(QStringLiteral("timeout")).toDouble(),
    };
    const QVariantMap headers{options.value(QStringLiteral("headers")).toMap()};
    for (auto header{headers.cbegin()}; header != headers.cend(); ++header) {
        request.headers.emplace_back(header.key().toLatin1(), header.value().toString().toUtf8());
    }
    std::unique_ptr<HttpReply> reply{send(request)};
    QQmlEngine::setObjectOwnership(reply.get(), QQmlEngine::JavaScriptOwnership);
    return reply.release();
}

} // namespace kode::sdk
