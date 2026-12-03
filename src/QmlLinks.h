#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

// Where C++ and QML meet, read from a header's text: clangd knows no QML, so
// a C++ member's uses in QML are found by name, then each confirmed by qmlls
// (its definition one of `lines`; docs/SEARCH.md, S3).
namespace kode::qml
{

// What QML calls a C++ member, and where qmlls says it is declared.
struct Exposed {
    QStringList names;
    // 0-based: the member's declaration, its Q_PROPERTY's.
    QList<qsizetype> lines;
};

// How the header `text` exposes `word`, declared at `line` (0-based), to
// QML: a property's name (from its own, READ, WRITE or NOTIFY) and its
// on…Changed handler, a signal's name and handler, a Q_INVOKABLE method's
// or a slot's name, a QML_ELEMENT class's QML name. No names: not exposed.
[[nodiscard]] Exposed exposedAt(const QString &text, qsizetype line, const QString &word);

// A place {line, column} clangd can find `word`'s references from, qmlls
// having pointed at `line`: a Q_PROPERTY's READ (else MEMBER) member's
// declaration, else `word` on that line.
struct Anchor {
    qsizetype line{0};
    qsizetype column{0};
    QString name;
};
[[nodiscard]] std::optional<Anchor> cppAnchor(const QString &text, qsizetype line, const QString &word);

} // namespace kode::qml
