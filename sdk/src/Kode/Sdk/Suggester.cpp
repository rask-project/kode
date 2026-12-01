#include "Suggester.h"

namespace kode::sdk
{

Suggester::Suggester(QObject *parent) : QObject{parent} {}

void Suggester::cancel(qint64 /*ticket*/) {}

void Suggester::accepted(DocumentRef * /*document*/, qint64 /*position*/, const QString & /*text*/) {}

void Suggester::answer(qint64 ticket, const QString &text)
{
    emit answered(ticket, text);
}

} // namespace kode::sdk
