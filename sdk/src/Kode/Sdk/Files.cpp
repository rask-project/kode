#include "Files.h"

#include "Host.h"

#include <QCoreApplication>
#include <QJSEngine>
#include <QPointer>
#include <QQmlEngine>

#include <utility>

namespace kode::sdk
{

namespace
{

QString noHost()
{
    return QCoreApplication::translate("Files", "Kode is not running this plugin.");
}

QJSValue entryValue(QJSEngine &engine, const FileEntry &entry)
{
    QJSValue value{engine.newObject()};
    value.setProperty(QStringLiteral("name"), entry.name);
    value.setProperty(QStringLiteral("size"), static_cast<double>(entry.size));
    value.setProperty(QStringLiteral("folder"), entry.folder());
    value.setProperty(QStringLiteral("exists"), entry.exists());
    return value;
}

// Calls a QML callback(error, value) if it is still callable.
void answer(const QJSValue &callback, const QString &error, const QJSValue &value = QJSValue{})
{
    if (callback.isCallable()) {
        callback.call({QJSValue{error}, value});
    }
}

} // namespace

Files::Files(QObject *parent) : QObject{parent} {}

void Files::read(const QUrl &file, const QObject *context, std::function<void(std::expected<QByteArray, QString>)> done)
{
    Host *const host{Host::instance()};
    if (host == nullptr) {
        done(std::unexpected{noHost()});
        return;
    }
    host->readFile(file, context, std::move(done));
}

void Files::write(
    const QUrl &file,
    const QByteArray &bytes,
    const QObject *context,
    std::function<void(std::expected<void, QString>)> done
)
{
    Host *const host{Host::instance()};
    if (host == nullptr) {
        done(std::unexpected{noHost()});
        return;
    }
    host->writeFile(file, bytes, context, std::move(done));
}

void Files::stat(const QUrl &url, const QObject *context, std::function<void(std::expected<FileEntry, QString>)> done)
{
    Host *const host{Host::instance()};
    if (host == nullptr) {
        done(std::unexpected{noHost()});
        return;
    }
    host->stat(url, context, std::move(done));
}

void Files::trash(const QUrl &url, const QObject *context, std::function<void(std::expected<void, QString>)> done)
{
    Host *const host{Host::instance()};
    if (host == nullptr) {
        done(std::unexpected{noHost()});
        return;
    }
    host->trash(url, context, std::move(done));
}

void Files::find(
    const QUrl &folder,
    const QString &query,
    qint32 limit,
    const QObject *context,
    const std::function<void(QList<QUrl>)> &done
)
{
    Host *const host{Host::instance()};
    if (host == nullptr) {
        done({});
        return;
    }
    host->findFiles(folder, query, limit, context, done);
}

void Files::list(
    const QUrl &folder,
    const QObject *context,
    std::function<void(std::expected<QList<FileEntry>, QString>)> done
)
{
    Host *const host{Host::instance()};
    if (host == nullptr) {
        done(std::unexpected{noHost()});
        return;
    }
    host->list(folder, context, std::move(done));
}

void Files::decorate(const QUrl &folder, const QList<FileDecoration> &files)
{
    if (Host *const host{Host::instance()}) {
        host->decorateFiles(folder, files);
    }
}

void Files::readText(const QUrl &file, const QJSValue &callback)
{
    read(file, this, [callback](const std::expected<QByteArray, QString> &result) {
        if (!result) {
            answer(callback, result.error());
            return;
        }
        answer(callback, {}, QJSValue{QString::fromUtf8(*result)});
    });
}

void Files::writeText(const QUrl &file, const QString &text, const QJSValue &callback)
{
    write(file, text.toUtf8(), this, [callback](const std::expected<void, QString> &result) {
        answer(callback, result ? QString{} : result.error());
    });
}

void Files::trash(const QUrl &url, const QJSValue &callback)
{
    trash(url, this, [callback](const std::expected<void, QString> &result) {
        answer(callback, result ? QString{} : result.error());
    });
}

void Files::stat(const QUrl &url, const QJSValue &callback)
{
    const QPointer<Files> self{this};
    stat(url, this, [self, callback](const std::expected<FileEntry, QString> &result) {
        QJSEngine *const engine{qjsEngine(self.data())};
        if (engine == nullptr) {
            return;
        }
        if (!result) {
            answer(callback, result.error());
            return;
        }
        answer(callback, {}, entryValue(*engine, *result));
    });
}

void Files::list(const QUrl &folder, const QJSValue &callback)
{
    const QPointer<Files> self{this};
    list(folder, this, [self, callback](const std::expected<QList<FileEntry>, QString> &result) {
        QJSEngine *const engine{qjsEngine(self.data())};
        if (engine == nullptr) {
            return;
        }
        if (!result) {
            answer(callback, result.error());
            return;
        }
        QJSValue entries{engine->newArray(static_cast<quint32>(result->size()))};
        for (qsizetype i{0}; i < result->size(); ++i) {
            entries.setProperty(static_cast<quint32>(i), entryValue(*engine, result->at(i)));
        }
        answer(callback, {}, entries);
    });
}

} // namespace kode::sdk
