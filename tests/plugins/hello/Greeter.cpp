#include "Greeter.h"

namespace kode::plugins::hello
{

Greeter::Greeter(QObject *parent) : QObject{parent} {}

QString Greeter::greet(const QString &greeting, const QString &name)
{
    return greeting + QStringLiteral(", ") + name;
}

} // namespace kode::plugins::hello
