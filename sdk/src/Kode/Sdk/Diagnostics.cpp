#include "Diagnostics.h"

#include "Host.h"

#include <QVariantMap>

#include <algorithm>

namespace kode::sdk
{

Diagnostics::Diagnostics(QObject *parent) : QObject{parent} {}

void Diagnostics::set(const QString &source, const QUrl &file, const QList<Problem> &problems)
{
    if (Host *const host{Host::instance()}; host != nullptr) {
        host->setProblems(source, file, problems);
    }
}

void Diagnostics::clear(const QString &source)
{
    if (Host *const host{Host::instance()}; host != nullptr) {
        host->clearProblems(source);
    }
}

void Diagnostics::setProblems(const QString &source, const QUrl &file, const QVariantList &problems)
{
    QList<Problem> list;
    list.reserve(problems.size());
    std::ranges::transform(problems, std::back_inserter(list), [](const QVariant &value) {
        const QVariantMap map{value.toMap()};
        return Problem{
            .message = map.value(QStringLiteral("message")).toString(),
            .code = map.value(QStringLiteral("code")).toString(),
            .link = map.value(QStringLiteral("link")).toString(),
            .line = map.value(QStringLiteral("line")).toLongLong(),
            .column = map.value(QStringLiteral("column"), 0).toLongLong(),
            .endLine = map.value(QStringLiteral("endLine"), -1).toLongLong(),
            .endColumn = map.value(QStringLiteral("endColumn"), -1).toLongLong(),
            .severity = map.value(QStringLiteral("severity"), Problem::Error).toLongLong(),
        };
    });
    set(source, file, list);
}

void Diagnostics::clearProblems(const QString &source)
{
    clear(source);
}

} // namespace kode::sdk
