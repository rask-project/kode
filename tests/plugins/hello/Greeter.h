#pragma once

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

namespace kode::plugins::hello
{

// C++ in a plugin: its library is loaded with its module.
class Greeter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
public:
    explicit Greeter(QObject *parent = nullptr);

    Q_INVOKABLE [[nodiscard]] static QString greet(const QString &greeting, const QString &name);
};

} // namespace kode::plugins::hello
