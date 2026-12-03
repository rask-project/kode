#include "QmlLinks.h"

#include <QRegularExpression>

#include <algorithm>
#include <array>

namespace kode::qml
{

using namespace Qt::StringLiterals;

namespace
{

// How far a class's QML_ELEMENT may be below its name, and a member's access label above it.
constexpr qsizetype classLines{40};
constexpr qsizetype memberLines{400};

QString capitalized(const QString &name)
{
    return name.isEmpty() ? name : name.first(1).toUpper() + name.sliced(1);
}

QString uncapitalized(const QString &name)
{
    return name.isEmpty() ? name : name.first(1).toLower() + name.sliced(1);
}

// A Q_PROPERTY's identifiers, in order.
QStringList identifiers(const QString &text)
{
    static const QRegularExpression identifier{u"[A-Za-z_]\\w*"_s};
    QStringList found;
    for (const QRegularExpressionMatch &match : identifier.globalMatch(text)) {
        found.append(match.captured());
    }
    return found;
}

// The names a property has in QML (a shared NOTIFY, as `changed`, would find every handler of it).
QStringList propertyNames(const QString &name)
{
    return {name, u"on%1Changed"_s.arg(capitalized(name))};
}

// The Q_PROPERTY of `lines` that `word` names, by its name or a member: its QML names.
QStringList propertyFor(const QStringList &lines, const QString &word)
{
    static constexpr std::array keywords{
        u"READ",
        u"WRITE",
        u"MEMBER",
        u"NOTIFY",
        u"RESET",
        u"BINDABLE",
        u"REVISION",
        u"DESIGNABLE",
        u"SCRIPTABLE",
        u"STORED",
        u"USER",
        u"CONSTANT",
        u"FINAL",
        u"REQUIRED",
    };
    for (const QString &line : lines) {
        const qsizetype open{line.indexOf(u"Q_PROPERTY("_s)};
        if (open < 0 || !line.contains(word)) {
            continue;
        }
        const QStringList words{identifiers(line.sliced(open + 11))};
        const auto first{std::ranges::find_if(words, [](const QString &each) {
            return std::ranges::contains(keywords, QStringView{each});
        })};
        if (first == words.begin()) {
            continue;
        }
        const QString name{*std::prev(first)};
        bool named{name == word};
        for (auto at{first}; at != words.end() && !named; ++at) {
            named = std::ranges::contains(keywords, QStringView{*at}) && std::next(at) != words.end() &&
                    *std::next(at) == word;
        }
        if (named) {
            return propertyNames(name);
        }
    }
    return {};
}

// The QML name of a class declared at `line` as `word`, when it is a QML type.
QStringList classFor(const QStringList &lines, qsizetype line, const QString &word)
{
    const QRegularExpression declared{u"\\b(?:class|struct)\\s+(?:\\w+\\s+)*%1\\b"_s.arg(word)};
    if (!declared.match(lines.at(line)).hasMatch()) {
        return {};
    }
    static const QRegularExpression named{u"QML_NAMED_ELEMENT\\((\\w+)\\)"_s};
    const qsizetype last{std::min(line + classLines, lines.size())};
    for (qsizetype at{line}; at < last; ++at) {
        if (const QRegularExpressionMatch match{named.match(lines.at(at))}; match.hasMatch()) {
            return {match.captured(1)};
        }
        if (lines.at(at).contains(u"QML_ELEMENT"_s)) {
            return {word};
        }
    }
    return {};
}

// A method declared at `line`: its QML names when it is Q_INVOKABLE, a signal or a slot.
QStringList methodFor(const QStringList &lines, qsizetype line, const QString &word)
{
    const QString &declaration{lines.at(line)};
    const bool invokable{
        declaration.contains(u"Q_INVOKABLE"_s) || (line > 0 && lines.at(line - 1).trimmed().endsWith(u"Q_INVOKABLE"_s))
    };
    if (invokable) {
        return {word};
    }
    static const QRegularExpression label{
        u"^\\s*(?:public|protected|private)?\\s*(Q_SIGNALS|signals|Q_SLOTS|slots)?\\s*:(?!:)"_s
    };
    const qsizetype first{std::max(qsizetype{0}, line - memberLines)};
    for (qsizetype at{line - 1}; at >= first; --at) {
        const QRegularExpressionMatch match{label.match(lines.at(at))};
        if (!match.hasMatch()) {
            continue;
        }
        const QString kind{match.captured(1)};
        if (kind.contains(u"SIGNALS"_s, Qt::CaseInsensitive)) {
            return {word, u"on"_s + capitalized(word)};
        }
        return kind.isEmpty() ? QStringList{} : QStringList{word};
    }
    return {};
}

} // namespace

QStringList namesInQml(const QString &text, qsizetype line, const QString &word)
{
    if (word.isEmpty()) {
        return {};
    }
    const QStringList lines{text.split(u'\n')};
    if (QStringList names{propertyFor(lines, word)}; !names.isEmpty()) {
        return names;
    }
    if (line < 0 || line >= lines.size()) {
        return {};
    }
    if (QStringList names{classFor(lines, line, word)}; !names.isEmpty()) {
        return names;
    }
    return lines.at(line).contains(word + u'(') || lines.at(line).contains(word + u" (") ? methodFor(lines, line, word)
                                                                                         : QStringList{};
}

QString declarationsInCpp(const QString &word)
{
    static const QRegularExpression changedHandler{u"^on([A-Z]\\w*)Changed$"_s};
    static const QRegularExpression handler{u"^on([A-Z]\\w*)$"_s};
    QStringList names{word};
    if (const QRegularExpressionMatch match{changedHandler.match(word)}; match.hasMatch()) {
        const QString property{uncapitalized(match.captured(1))};
        names.append({property, property + u"Changed"_s});
    } else if (const QRegularExpressionMatch signal{handler.match(word)}; signal.hasMatch()) {
        names.append(uncapitalized(signal.captured(1)));
    }
    for (QString &name : names) {
        name = QRegularExpression::escape(name);
    }
    const QString any{names.join(u'|')};
    return u"Q_PROPERTY\\([^)]*\\b(?:%1)\\b|\\b(?:%1)\\s*\\("_s.arg(any);
}

} // namespace kode::qml
