#include "Diff.h"

#include "Host.h"

namespace kode::sdk
{

void Diff::lines(
    const QString &before,
    const QString &after,
    const QObject *context,
    std::function<void(QList<LineChange>)> done
)
{
    Host *const host{Host::instance()};
    if (host == nullptr) {
        done({});
        return;
    }
    host->diffLines(before, after, context, std::move(done));
}

} // namespace kode::sdk
