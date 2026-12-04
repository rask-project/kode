#pragma once

#include <Kode/Sdk/Types.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QList>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::sdk
{

// SDK 1.8: a plugin's problems in files (a build's errors), shown as the
// language server's are — waves, the status bar's count and list, the tip —
// beside the server's and the linter's. Each `source` ("cmake") is a set of
// its own: setting a file's replaces that source's last there. A file not
// open shows them once it opens; edits move them until set again.
class KODE_SDK_EXPORT Diagnostics : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit Diagnostics(QObject *parent = nullptr);

    // Empty `problems`: none of `source` in `file`.
    static void set(const QString &source, const QUrl &file, const QList<Problem> &problems);
    // Every file's problems of `source` gone.
    static void clear(const QString &source);

    // problems: [{line, column, endLine, endColumn, severity, message, code, link}…], only line and message required.
    Q_INVOKABLE void setProblems(const QString &source, const QUrl &file, const QVariantList &problems);
    Q_INVOKABLE void clearProblems(const QString &source);
};

} // namespace kode::sdk
