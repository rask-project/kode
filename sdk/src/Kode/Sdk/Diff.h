#pragma once

#include <Kode/Sdk/Types.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QList>
#include <QObject>
#include <QString>

#include <functional>

namespace kode::sdk
{

// SDK 1.6: the lines that differ between two texts (Myers' diff, Kode's),
// worked out off the GUI thread; the answer comes on the GUI thread, unless
// `context` was destroyed first. A line differs by its text and its '\n'.
class KODE_SDK_EXPORT Diff
{
public:
    static void lines(
        const QString &before,
        const QString &after,
        const QObject *context,
        std::function<void(QList<LineChange>)> done
    );
};

} // namespace kode::sdk
