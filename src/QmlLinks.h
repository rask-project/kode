#pragma once

#include <QString>
#include <QStringList>

// Where C++ and QML meet, read from the text: clangd knows no QML and qmlls
// knows C++ only as types, so a symbol's uses across the two are found by
// name (docs/SEARCH.md, S3).
namespace kode::qml
{

// The names QML uses `word` by, when the header `text` exposes it at
// `line` (0-based, where the C++ declaration is) or by a Q_PROPERTY:
// a property's name (from its own, READ, WRITE or NOTIFY) and its
// on…Changed handler, a signal's name and handler, a Q_INVOKABLE method's
// or a slot's name, a QML_ELEMENT class's QML name. Empty: not exposed.
[[nodiscard]] QStringList namesInQml(const QString &text, qsizetype line, const QString &word);

// A pattern for the C++ declarations a QML name may stand for: a
// Q_PROPERTY of that name, a Q_INVOKABLE method, a signal, slot or other
// method of it; an on…/on…Changed handler's signal or property.
[[nodiscard]] QString declarationsInCpp(const QString &word);

} // namespace kode::qml
