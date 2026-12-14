#include "LanguageServer.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QVariantList>

#include <algorithm>
#include <optional>
#include <utility>

namespace kode::lsp
{

namespace
{

// How long quitting waits for a server to exit before killing it.
constexpr qint32 exitWaitMs{300};

QJsonObject clientCapabilities()
{
    return {
        {QStringLiteral("general"),
         QJsonObject{{QStringLiteral("positionEncodings"), QJsonArray{QStringLiteral("utf-16")}}}},
        {QStringLiteral("window"), QJsonObject{{QStringLiteral("workDoneProgress"), true}}},
        {QStringLiteral("workspace"),
         QJsonObject{
             {QStringLiteral("semanticTokens"), QJsonObject{{QStringLiteral("refreshSupport"), true}}},
             {QStringLiteral("applyEdit"), true},
         }},
        {QStringLiteral("textDocument"),
         QJsonObject{
             {QStringLiteral("synchronization"), QJsonObject{{QStringLiteral("dynamicRegistration"), false}}},
             {QStringLiteral("publishDiagnostics"),
              QJsonObject{
                  {QStringLiteral("versionSupport"), true},
                  {QStringLiteral("codeDescriptionSupport"), true},
                  // clangd's: each problem's fixes come with it.
                  {QStringLiteral("codeActionsInline"), true},
              }},
             {QStringLiteral("semanticTokens"),
              QJsonObject{
                  {QStringLiteral("requests"),
                   QJsonObject{{QStringLiteral("full"), QJsonObject{{QStringLiteral("delta"), true}}}}},
                  {QStringLiteral("tokenTypes"), QJsonArray{}},
                  {QStringLiteral("tokenModifiers"), QJsonArray{}},
                  {QStringLiteral("formats"), QJsonArray{QStringLiteral("relative")}},
              }},
             // Code actions as literals (a title and an edit or a command).
             {QStringLiteral("codeAction"),
              QJsonObject{
                  {QStringLiteral("codeActionLiteralSupport"),
                   QJsonObject{
                       {QStringLiteral("codeActionKind"),
                        QJsonObject{
                            {QStringLiteral("valueSet"),
                             QJsonArray{
                                 QString{},
                                 QStringLiteral("quickfix"),
                                 QStringLiteral("refactor"),
                                 QStringLiteral("refactor.extract"),
                                 QStringLiteral("refactor.inline"),
                                 QStringLiteral("refactor.rewrite"),
                                 QStringLiteral("source"),
                                 QStringLiteral("source.organizeImports"),
                             }},
                        }},
                   }},
                  {QStringLiteral("isPreferredSupport"), true},
              }},
             {QStringLiteral("formatting"), QJsonObject{{QStringLiteral("dynamicRegistration"), false}}},
             {QStringLiteral("rangeFormatting"), QJsonObject{{QStringLiteral("dynamicRegistration"), false}}},
             // Plain text only: no snippets to expand.
             {QStringLiteral("completion"),
              QJsonObject{
                  {QStringLiteral("completionItem"), QJsonObject{{QStringLiteral("snippetSupport"), false}}},
                  {QStringLiteral("contextSupport"), true},
              }},
         }},
    };
}

} // namespace

LanguageServer::LanguageServer(
    const QString &program,
    const QStringList &arguments,
    const QJsonObject &options,
    const QString &path,
    const QUrl &root,
    const QStringList &launcher
)
    : m_program{program}
    , m_arguments{arguments}
    , m_launcher{launcher}
    , m_root{root}
{
    QProcessEnvironment environment{QProcessEnvironment::systemEnvironment()};
    environment.insert(QStringLiteral("PATH"), path);
    m_process.setProcessEnvironment(environment);
    m_process.setWorkingDirectory(root.toLocalFile());
    m_process.setStandardErrorFile(QProcess::nullDevice());
    if (launcher.isEmpty()) {
        m_process.setProgram(program);
        m_process.setArguments(arguments);
    } else {
        // Its stderr dropped where it runs: a launcher may join it to stdout, the protocol's.
        m_process.setProgram(launcher.first());
        m_process.setArguments(
            launcher.sliced(1) +
            QStringList{
                QStringLiteral("sh"),
                QStringLiteral("-c"),
                QStringLiteral("exec \"$@\" 2>/dev/null"),
                QStringLiteral("sh"),
                program
            } +
            arguments
        );
    }
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &LanguageServer::readOutput);
    connect(&m_process, &QProcess::finished, this, &LanguageServer::finished);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            emit finished();
        }
    });
    m_process.start();
    initialize(options);
}

LanguageServer::LanguageServer(
    remote::Host &host,
    const QString &program,
    const QStringList &arguments,
    const QJsonObject &options,
    const QUrl &root
)
    : m_remote{std::make_unique<remote::RemoteProcess>(host, program, arguments, root.path())}
    , m_program{program}
    , m_arguments{arguments}
    , m_root{root}
{
    connect(m_remote.get(), &remote::RemoteProcess::output, this, &LanguageServer::received);
    connect(m_remote.get(), &remote::RemoteProcess::finished, this, &LanguageServer::finished);
    initialize(options);
}

LanguageServer::~LanguageServer()
{
    if (m_remote != nullptr) {
        // Told to go; the agent stops it (SIGTERM) when this process goes.
        m_remote->disconnect(this);
        write(
            {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
             {QStringLiteral("id"), m_nextId++},
             {QStringLiteral("method"), QStringLiteral("shutdown")}}
        );
        write({{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("method"), QStringLiteral("exit")}});
        m_remote->closeInput();
        return;
    }
    if (m_process.state() == QProcess::NotRunning) {
        return;
    }
    disconnect(&m_process, nullptr, this, nullptr);
    write(
        {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
         {QStringLiteral("id"), m_nextId++},
         {QStringLiteral("method"), QStringLiteral("shutdown")}}
    );
    write({{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("method"), QStringLiteral("exit")}});
    m_process.closeWriteChannel();
    if (!m_process.waitForFinished(exitWaitMs)) {
        m_process.kill();
        m_process.waitForFinished(exitWaitMs);
    }
}

QString LanguageServer::activity() const
{
    if ((m_flags & Initialized) == 0U) {
        return tr("Starting");
    }
    if (m_progress.isEmpty()) {
        return {};
    }
    const Progress &latest{m_progress.constLast()};
    QString text{latest.title};
    if (!text.isEmpty()) {
        text[0] = text[0].toUpper();
    }
    if (!latest.message.isEmpty()) {
        text += u' ' + latest.message;
    }
    if (latest.percentage >= 0) {
        text += QStringLiteral(" (%1%)").arg(latest.percentage);
    }
    return text;
}

void LanguageServer::initialize(const QJsonObject &options)
{
    QJsonObject params{
        // Not on a host: servers watching that process there (Node's) would end, finding none.
        {QStringLiteral("processId"),
         m_remote != nullptr ? QJsonValue{} : QJsonValue{QCoreApplication::applicationPid()}},
        {QStringLiteral("clientInfo"),
         QJsonObject{
             {QStringLiteral("name"), QCoreApplication::applicationName()},
             {QStringLiteral("version"), QCoreApplication::applicationVersion()},
         }},
        {QStringLiteral("rootUri"), m_root.toString()},
        {QStringLiteral("workspaceFolders"),
         QJsonArray{QJsonObject{
             {QStringLiteral("uri"), m_root.toString()},
             {QStringLiteral("name"), QDir{m_root.toLocalFile()}.dirName()},
         }}},
        {QStringLiteral("capabilities"), clientCapabilities()},
    };
    if (!options.isEmpty()) {
        params.insert(QStringLiteral("initializationOptions"), options);
    }
    const QJsonObject message{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("id"), m_nextId},
        {QStringLiteral("method"), QStringLiteral("initialize")},
        {QStringLiteral("params"), params},
    };
    m_pending.insert(m_nextId++, [this](const QJsonValue &result) {
        const QJsonValue sync{result[QStringLiteral("capabilities")][QStringLiteral("textDocumentSync")]};
        m_sync = sync.isObject() ? sync[QStringLiteral("change")].toInteger(FullSync) : sync.toInteger(FullSync);
        const QJsonValue semantic{result[QStringLiteral("capabilities")][QStringLiteral("semanticTokensProvider")]};
        const QJsonValue full{semantic[QStringLiteral("full")]};
        if (semantic.isObject() && (full.toBool() || full.isObject())) {
            m_flags |= SemanticTokens;
            if (full[QStringLiteral("delta")].toBool()) {
                m_flags |= SemanticDelta;
            }
            const QJsonValue legend{semantic[QStringLiteral("legend")]};
            const QJsonArray types(legend[QStringLiteral("tokenTypes")].toArray());
            const QJsonArray modifiers(legend[QStringLiteral("tokenModifiers")].toArray());
            std::ranges::transform(types, std::back_inserter(m_tokenTypes), [](const QJsonValue &type) {
                return type.toString();
            });
            std::ranges::transform(modifiers, std::back_inserter(m_tokenModifiers), [](const QJsonValue &modifier) {
                return modifier.toString();
            });
        }
        const QJsonValue completion{result[QStringLiteral("capabilities")][QStringLiteral("completionProvider")]};
        if (completion.isObject()) {
            m_flags |= Completes;
            const QJsonArray triggers(completion[QStringLiteral("triggerCharacters")].toArray());
            std::ranges::transform(triggers, std::back_inserter(m_completionTriggers), [](const QJsonValue &trigger) {
                return trigger.toString();
            });
        }
        // A provider is `true` or its options.
        const auto offers{[&result](const QString &provider) {
            const QJsonValue value{result[QStringLiteral("capabilities")][provider]};
            return value.toBool() || value.isObject();
        }};
        if (offers(QStringLiteral("documentFormattingProvider"))) {
            m_flags |= Formats;
        }
        if (offers(QStringLiteral("documentRangeFormattingProvider"))) {
            m_flags |= FormatsRange;
        }
        m_flags |= Initialized;
        write(
            {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
             {QStringLiteral("method"), QStringLiteral("initialized")},
             {QStringLiteral("params"), QJsonObject{}}}
        );
        for (const QJsonObject &queued : std::as_const(m_queued)) {
            write(queued);
        }
        m_queued.clear();
        emit activityChanged();
    });
    write(message);
}

void LanguageServer::notify(const QString &method, const QJsonValue &params)
{
    send(
        {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
         {QStringLiteral("method"), method},
         {QStringLiteral("params"), params}}
    );
}

void LanguageServer::request(const QString &method, const QJsonValue &params, Handler handler)
{
    m_pending.insert(m_nextId, std::move(handler));
    send(
        {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
         {QStringLiteral("id"), m_nextId++},
         {QStringLiteral("method"), method},
         {QStringLiteral("params"), params}}
    );
}

void LanguageServer::send(const QJsonObject &message)
{
    if ((m_flags & Initialized) == 0U) {
        m_queued.append(message);
        return;
    }
    write(message);
}

void LanguageServer::write(const QJsonObject &message)
{
    if (m_remote != nullptr) {
        m_remote->write(frame(message));
        return;
    }
    m_process.write(frame(message));
}

void LanguageServer::readOutput()
{
    received(m_process.readAllStandardOutput());
}

void LanguageServer::received(const QByteArray &bytes)
{
    m_reader.append(bytes);
    while (true) {
        const auto next{m_reader.next()};
        // A malformed message is skipped; the stream goes on after it.
        if (!next.has_value()) {
            continue;
        }
        const std::optional<QJsonObject> &message{*next};
        if (!message.has_value()) {
            return;
        }
        handle(*message);
    }
}

void LanguageServer::handle(const QJsonObject &message)
{
    const QJsonValue id{message[QStringLiteral("id")]};
    const QString method{message[QStringLiteral("method")].toString()};
    if (method == QLatin1String("workspace/applyEdit")) {
        emit editRequested(message[QStringLiteral("params")][QStringLiteral("edit")].toObject());
        write(
            {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
             {QStringLiteral("id"), id},
             {QStringLiteral("result"), QJsonObject{{QStringLiteral("applied"), true}}}}
        );
        return;
    }
    if (!method.isEmpty() && !id.isUndefined()) {
        answer(message);
        if (method == QLatin1String("workspace/semanticTokens/refresh")) {
            emit semanticTokensRefresh();
        }
        return;
    }
    if (method == QLatin1String("textDocument/publishDiagnostics")) {
        const QJsonObject params{message[QStringLiteral("params")].toObject()};
        emit diagnosticsPublished(
            QUrl{params[QStringLiteral("uri")].toString()},
            params[QStringLiteral("version")].toInteger(-1),
            params[QStringLiteral("diagnostics")].toArray()
        );
        return;
    }
    if (method == QLatin1String("$/progress")) {
        progress(message[QStringLiteral("params")].toObject());
        return;
    }
    if (method == QLatin1String("textDocument/clangd.fileStatus")) {
        const QJsonObject params{message[QStringLiteral("params")].toObject()};
        emit fileStatusChanged(
            QUrl{params[QStringLiteral("uri")].toString()},
            params[QStringLiteral("state")].toString()
        );
        return;
    }
    if (!method.isEmpty()) {
        return;
    }
    const qint64 key{id.toInteger(-1)};
    if (!m_pending.contains(key)) {
        return;
    }
    const Handler handler{m_pending.take(key)};
    handler(message[QStringLiteral("result")]);
}

void LanguageServer::progress(const QJsonObject &params)
{
    // A token is a string or a number.
    const QString token{params[QStringLiteral("token")].toVariant().toString()};
    const QJsonValue value{params[QStringLiteral("value")]};
    const QString kind{value[QStringLiteral("kind")].toString()};
    const auto found{std::ranges::find(m_progress, token, &Progress::token)};
    if (kind == QLatin1String("end")) {
        if (found != m_progress.end()) {
            m_progress.erase(found);
            emit activityChanged();
        }
        return;
    }
    if (kind == QLatin1String("begin") && found == m_progress.end()) {
        m_progress.append(Progress{.token = token, .title = value[QStringLiteral("title")].toString()});
    }
    const auto entry{std::ranges::find(m_progress, token, &Progress::token)};
    if (entry == m_progress.end()) {
        return;
    }
    if (value[QStringLiteral("message")].isString()) {
        entry->message = value[QStringLiteral("message")].toString();
    }
    if (value[QStringLiteral("percentage")].isDouble()) {
        entry->percentage = value[QStringLiteral("percentage")].toInteger();
    }
    emit activityChanged();
}

void LanguageServer::answer(const QJsonObject &request)
{
    // workspace/configuration asks for one value per item: none for each.
    QJsonValue result{QJsonValue::Null};
    if (request[QStringLiteral("method")].toString() == QLatin1String("workspace/configuration")) {
        const QJsonArray items(request[QStringLiteral("params")][QStringLiteral("items")].toArray());
        result = QJsonArray::fromVariantList(QVariantList(items.size()));
    }
    write(
        {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
         {QStringLiteral("id"), request[QStringLiteral("id")]},
         {QStringLiteral("result"), result}}
    );
}

} // namespace kode::lsp
