#include "JsonRpc.h"

#include "Process.h"

#include <QCoreApplication>
#include <QJSEngine>
#include <QJsonDocument>
#include <QQmlEngine>

#include <utility>

using namespace Qt::StringLiterals;

namespace kode::sdk
{

namespace
{

const QByteArray lengthHeader{"content-length:"};

// A JS value as JSON (undefined: none).
QJsonValue jsonOf(const QJSValue &value)
{
    return value.isUndefined() ? QJsonValue{} : QJsonValue::fromVariant(value.toVariant(QJSValue::ConvertJSObjects));
}

QJsonValue idOf(const QVariant &id)
{
    return QJsonValue::fromVariant(id);
}

} // namespace

JsonRpc::JsonRpc(QObject *parent) : QObject{parent} {}

JsonRpc::~JsonRpc() = default;

void JsonRpc::setProcess(Process *process)
{
    if (m_process == process) {
        return;
    }
    if (m_process != nullptr) {
        disconnect(m_process, nullptr, this, nullptr);
    }
    m_process = process;
    m_buffer.clear();
    failPending();
    if (m_process != nullptr) {
        connect(m_process, &Process::readyRead, this, &JsonRpc::read);
        connect(m_process, &Process::started, this, [this] { m_buffer.clear(); });
        connect(m_process, &Process::finished, this, [this] {
            read();
            failPending();
        });
    }
    emit processChanged();
}

void JsonRpc::setFraming(Framing framing)
{
    if (framing != this->framing()) {
        m_flags = framing == Lines ? (m_flags | LinesFraming) : (m_flags & ~LinesFraming);
        emit framingChanged();
    }
}

void JsonRpc::request(const QString &method, const QJsonValue &params, const QObject *context, Answer answer)
{
    if (m_process == nullptr || !m_process->isRunning()) {
        answer(std::unexpected{Error{.message = tr("The program is not running."), .data = {}, .code = -32000}});
        return;
    }
    const qint64 id{m_nextId++};
    m_pending.insert(id, Pending{.context = context != nullptr ? context : this, .answer = std::move(answer)});
    QJsonObject message{{u"jsonrpc"_s, u"2.0"_s}, {u"id"_s, id}, {u"method"_s, method}};
    if (!params.isUndefined() && !params.isNull()) {
        message.insert(u"params"_s, params);
    }
    send(message);
}

void JsonRpc::notify(const QString &method, const QJsonValue &params)
{
    QJsonObject message{{u"jsonrpc"_s, u"2.0"_s}, {u"method"_s, method}};
    if (!params.isUndefined() && !params.isNull()) {
        message.insert(u"params"_s, params);
    }
    send(message);
}

void JsonRpc::respond(const QJsonValue &id, const QJsonValue &result)
{
    send({{u"jsonrpc"_s, u"2.0"_s}, {u"id"_s, id}, {u"result"_s, result.isUndefined() ? QJsonValue{} : result}});
}

void JsonRpc::respondError(const QJsonValue &id, qint64 code, const QString &message)
{
    send({
        {u"jsonrpc"_s, u"2.0"_s},
        {u"id"_s, id},
        {u"error"_s, QJsonObject{{u"code"_s, code}, {u"message"_s, message}}},
    });
}

void JsonRpc::request(const QString &method, const QJSValue &params, const QJSValue &callback)
{
    request(method, jsonOf(params), this, [this, callback](std::expected<QJsonValue, Error> answer) {
        QJSEngine *const engine{qjsEngine(this)};
        if (!callback.isCallable() || engine == nullptr) {
            return;
        }
        if (answer) {
            QJSValue(callback).call({QJSValue{QJSValue::NullValue}, engine->toScriptValue(answer->toVariant())});
            return;
        }
        QJSValue error{engine->newObject()};
        error.setProperty(u"code"_s, static_cast<double>(answer.error().code));
        error.setProperty(u"message"_s, answer.error().message);
        error.setProperty(u"data"_s, engine->toScriptValue(answer.error().data.toVariant()));
        QJSValue(callback).call({error, QJSValue{}});
    });
}

void JsonRpc::notify(const QString &method, const QJSValue &params)
{
    notify(method, jsonOf(params));
}

void JsonRpc::respond(const QVariant &id, const QJSValue &result)
{
    respond(idOf(id), jsonOf(result));
}

void JsonRpc::respondError(const QVariant &id, qint32 code, const QString &message)
{
    respondError(idOf(id), qint64{code}, message);
}

void JsonRpc::read()
{
    if (m_process == nullptr) {
        return;
    }
    m_buffer.append(m_process->readAll());
    const QPointer<JsonRpc> self{this};
    for (QByteArray message{nextMessage()}; !message.isEmpty(); message = nextMessage()) {
        received(message);
        // A handler may have destroyed it.
        if (self == nullptr) {
            return;
        }
    }
}

QByteArray JsonRpc::nextMessage()
{
    if (framing() == Lines) {
        for (qsizetype end{m_buffer.indexOf('\n')}; end >= 0; end = m_buffer.indexOf('\n')) {
            QByteArray line{m_buffer.first(end).trimmed()};
            m_buffer.remove(0, end + 1);
            if (!line.isEmpty()) {
                return line;
            }
        }
        return {};
    }
    for (qsizetype headersEnd{m_buffer.indexOf("\r\n\r\n")}; headersEnd >= 0;
         headersEnd = m_buffer.indexOf("\r\n\r\n")) {
        qsizetype length{-1};
        for (const QByteArray &header : m_buffer.first(headersEnd).split('\n')) {
            if (header.trimmed().toLower().startsWith(lengthHeader)) {
                length = header.trimmed().mid(lengthHeader.size()).trimmed().toLongLong();
            }
        }
        const qsizetype bodyStart{headersEnd + 4};
        if (length < 0) {
            // Not a frame: dropped up to its end.
            m_buffer.remove(0, bodyStart);
            continue;
        }
        if (m_buffer.size() - bodyStart < length) {
            return {};
        }
        QByteArray body{m_buffer.sliced(bodyStart, length)};
        m_buffer.remove(0, bodyStart + length);
        return body;
    }
    return {};
}

void JsonRpc::received(const QByteArray &bytes)
{
    const QJsonObject message{QJsonDocument::fromJson(bytes).object()};
    const QJsonValue id{message.value(u"id"_s)};
    const QString method{message.value(u"method"_s).toString()};
    if (!method.isEmpty()) {
        const QVariant params{message.value(u"params"_s).toVariant()};
        if (id.isUndefined()) {
            emit notified(method, params);
        } else {
            emit requested(id.toVariant(), method, params);
        }
        return;
    }
    const auto pending{m_pending.find(id.toInteger(-1))};
    if (id.isUndefined() || pending == m_pending.end()) {
        return;
    }
    const Pending waiting{std::move(*pending)};
    m_pending.erase(pending);
    if (waiting.context == nullptr) {
        return;
    }
    if (message.contains(u"error"_s)) {
        const QJsonObject error{message.value(u"error"_s).toObject()};
        waiting.answer(std::unexpected{Error{
            .message = error.value(u"message"_s).toString(),
            .data = error.value(u"data"_s),
            .code = error.value(u"code"_s).toInteger(),
        }});
        return;
    }
    waiting.answer(message.value(u"result"_s));
}

void JsonRpc::send(const QJsonObject &message)
{
    if (m_process == nullptr) {
        return;
    }
    const QByteArray body{QJsonDocument{message}.toJson(QJsonDocument::Compact)};
    if (framing() == Lines) {
        m_process->write(body + '\n');
        return;
    }
    m_process->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
}

void JsonRpc::failPending()
{
    const QHash<qint64, Pending> pending{std::exchange(m_pending, {})};
    for (const Pending &waiting : pending) {
        if (waiting.context != nullptr) {
            waiting.answer(std::unexpected{Error{.message = tr("The program ended."), .data = {}, .code = -32000}});
        }
    }
}

} // namespace kode::sdk
