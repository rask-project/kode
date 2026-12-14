#include "tst_lsp.h"

#include "Document.h"
#include "Fixes.h"
#include "HostInstall.h"
#include "LanguageServers.h"
#include "Protocol.h"
#include "SemanticStyle.h"
#include "SemanticTokens.h"
#include "TextDocument.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

using kode::TextDocument;
using namespace Qt::StringLiterals;
using kode::lsp::frame;
using kode::lsp::MessageReader;

namespace
{

QJsonObject message(qint32 id)
{
    return {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), id}};
}

} // namespace

void TestLsp::readsMessagesArrivingInPieces()
{
    const QByteArray bytes{frame(message(7))};
    MessageReader reader;
    for (qsizetype i{0}; i < bytes.size() - 1; ++i) {
        reader.append(bytes.sliced(i, 1));
        const auto next{reader.next()};
        QVERIFY(next.has_value());
        QVERIFY(!next->has_value());
    }
    reader.append(bytes.sliced(bytes.size() - 1));
    const auto next{reader.next()};
    QVERIFY(next.has_value() && next->has_value());
    QCOMPARE((**next)[QStringLiteral("id")].toInt(), 7);
}

void TestLsp::readsSeveralMessagesAtOnce()
{
    MessageReader reader;
    reader.append(frame(message(1)) + frame(message(2)));
    const auto first{reader.next()};
    const auto second{reader.next()};
    QCOMPARE((**first)[QStringLiteral("id")].toInt(), 1);
    QCOMPARE((**second)[QStringLiteral("id")].toInt(), 2);
    QVERIFY(!reader.next()->has_value());
}

void TestLsp::skipsAMalformedMessage()
{
    MessageReader reader;
    reader.append(QByteArrayLiteral("Content-Length: 3\r\n\r\n{x}") + frame(message(3)));
    QVERIFY(!reader.next().has_value());
    const auto next{reader.next()};
    QCOMPARE((**next)[QStringLiteral("id")].toInt(), 3);
}

void TestLsp::diagnosticsMoveWithEdits()
{
    TextDocument document;
    document.setText(QStringLiteral("int a = b;\nint c = d;\n"));
    document.setDiagnostics({
        {.message = QStringLiteral("d"), .start = 19, .end = 20, .severity = TextDocument::Diagnostic::Warning},
        {.message = QStringLiteral("b"), .start = 8, .end = 9, .severity = TextDocument::Diagnostic::Error},
    });
    QCOMPARE(document.diagnostics().first().message, QStringLiteral("b"));
    QCOMPARE(document.errorCount(), 1);
    QCOMPARE(document.warningCount(), 1);
    // Two characters before both: they move.
    document.replace(0, 0, QStringLiteral("//"), false, {});
    QCOMPARE(document.diagnostics().at(0).start, 10);
    QCOMPARE(document.diagnostics().at(1).start, 21);
    // Over the first one: it shrinks to the edit's end.
    document.replace(9, 3, QStringLiteral("x"), false, {});
    QCOMPARE(document.diagnostics().at(0).start, 10);
    QCOMPARE(document.diagnostics().at(0).end, 10);
    QCOMPARE(document.diagnostics().at(1).start, 19);
}

void TestLsp::newTextClearsDiagnostics()
{
    TextDocument document;
    document.setText(QStringLiteral("x\n"));
    document.setDiagnostics({{.message = QStringLiteral("x"), .start = 0, .end = 1, .severity = 1}});
    document.setText(QStringLiteral("y\n"));
    QVERIFY(document.diagnostics().isEmpty());
}

void TestLsp::clangdReportsAnError()
{
    const QStringList folders{
        qEnvironmentVariable("PATH").split(u':') +
        QStringList{QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")}
    };
    const QString xcode{
        QStringLiteral("/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clangd")
    };
    if (QStandardPaths::findExecutable(QStringLiteral("clangd"), folders).isEmpty() &&
        !QFileInfo{xcode}.isExecutable()) {
        QSKIP("clangd is not installed");
    }
    const QTemporaryDir folder;
    const QString path{folder.filePath(QStringLiteral("main.cpp"))};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("int main() { return undefinedName; }\n");
    file.close();

    kode::Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(path)));
    kode::lsp::LanguageServers servers;
    servers.add(&document);
    QTRY_VERIFY_WITH_TIMEOUT(document.textDocument()->errorCount() == 1, 30000);
    const TextDocument::Diagnostic &error{document.textDocument()->diagnostics().first()};
    QCOMPARE(
        document.textDocument()->text().mid(error.start, error.end - error.start),
        QStringLiteral("undefinedName")
    );

    // Fixed: the server hears of the edit and drops the error.
    document.textDocument()->replace(error.start, error.end - error.start, QStringLiteral("0"), false, {});
    QTRY_VERIFY_WITH_TIMEOUT(document.textDocument()->errorCount() == 0, 30000);
    servers.remove(&document);
}

void TestLsp::clangdRunsThroughAToolCommand()
{
    const QStringList folders{
        qEnvironmentVariable("PATH").split(u':') +
        QStringList{QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")}
    };
    if (QStandardPaths::findExecutable(QStringLiteral("clangd"), folders).isEmpty()) {
        QSKIP("clangd is not on the PATH");
    }
    const QTemporaryDir folder;
    const QString path{folder.filePath(QStringLiteral("main.cpp"))};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("int main() { return undefinedName; }\n");
    file.close();
    // A stand-in container: what runs through it logged, then run here.
    const QString log{folder.filePath(QStringLiteral("launched.log"))};
    const QStringList prefix{
        QStringLiteral("sh"),
        QStringLiteral("-c"),
        QStringLiteral("printf '%s\\n' \"$*\" >> '") + log + QStringLiteral("'; exec \"$@\""),
        QStringLiteral("sh"),
    };

    kode::Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(path)));
    kode::lsp::LanguageServers servers;
    servers.setToolCommand(QUrl::fromLocalFile(folder.path()), prefix);
    servers.add(&document);
    QTRY_VERIFY_WITH_TIMEOUT(document.textDocument()->errorCount() == 1, 30000);
    QFile launched{log};
    QVERIFY(launched.open(QIODevice::ReadOnly));
    const QStringList lines{QString::fromUtf8(launched.readAll()).split(u'\n', Qt::SkipEmptyParts)};
    // Looked up there, then run there by the path found, its stderr dropped.
    QCOMPARE(lines.size(), 2);
    QVERIFY(lines.first().contains(QStringLiteral("command -v")));
    QVERIFY2(lines.last().startsWith(QStringLiteral("sh -c exec \"$@\" 2>/dev/null sh /")), qPrintable(lines.last()));
    QVERIFY(lines.last().contains(QStringLiteral("clangd")));
    servers.remove(&document);
}

void TestLsp::clangdCompletesAMember()
{
    const QStringList folders{
        qEnvironmentVariable("PATH").split(u':') +
        QStringList{QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")}
    };
    if (QStandardPaths::findExecutable(QStringLiteral("clangd"), folders).isEmpty()) {
        QSKIP("clangd is not installed");
    }
    const QTemporaryDir folder;
    const QString path{folder.filePath(QStringLiteral("main.cpp"))};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("struct S { int member; };\nint main() { S s; return s.; }\n");
    file.close();

    kode::Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(path)));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders(folders);
    servers.add(&document);
    // Once the server knows the file (it reports on it), ask after "s.".
    QTRY_VERIFY_WITH_TIMEOUT(!servers.completionTriggers(&document).isEmpty(), 30000);
    const qsizetype position{document.textDocument()->text().indexOf(QStringLiteral("s.;")) + 2};
    QSignalSpy found{&servers, &kode::lsp::LanguageServers::completionsFound};
    const qint32 ticket{servers.requestCompletion(&document, position, QStringLiteral("."))};
    QVERIFY(ticket != 0);
    QTRY_VERIFY_WITH_TIMEOUT(!found.isEmpty(), 30000);
    QCOMPARE(found.first().at(0).toInt(), ticket);
    const QJsonArray items(found.first().at(1).toJsonArray());
    QVERIFY(std::ranges::any_of(items, [](const QJsonValue &item) {
        return item[QStringLiteral("label")].toString().contains(QStringLiteral("member"));
    }));
    servers.remove(&document);
}

namespace
{

const QStringList clangdTypes{
    u"variable"_s, u"variable"_s,  u"parameter"_s,     u"function"_s, u"method"_s,     u"function"_s, u"property"_s,
    u"variable"_s, u"class"_s,     u"interface"_s,     u"enum"_s,     u"enumMember"_s, u"type"_s,     u"type"_s,
    u"unknown"_s,  u"namespace"_s, u"typeParameter"_s, u"concept"_s,  u"type"_s,       u"macro"_s,    u"modifier"_s,
    u"operator"_s, u"bracket"_s,   u"label"_s,         u"comment"_s,
};
const QStringList clangdModifiers{
    u"declaration"_s,
    u"definition"_s,
    u"deprecated"_s,
    u"deduced"_s,
    u"readonly"_s,
    u"static"_s,
    u"abstract"_s,
    u"virtual"_s,
    u"dependentName"_s,
    u"defaultLibrary"_s,
    u"usedAsMutableReference"_s,
    u"usedAsMutablePointer"_s,
    u"constructorOrDestructor"_s,
    u"userDefined"_s,
    u"functionScope"_s,
    u"classScope"_s,
    u"fileScope"_s,
    u"globalScope"_s,
};

quint32 modifier(const QString &name)
{
    return 1U << static_cast<quint32>(clangdModifiers.indexOf(name));
}

quint32 type(const QString &name)
{
    return static_cast<quint32>(clangdTypes.indexOf(name));
}

} // namespace

void TestLsp::legendStylesAsQtCreator()
{
    namespace semantic = kode::semantic;
    const kode::lsp::SemanticLegend legend{clangdTypes, clangdModifiers, false};
    QCOMPARE(legend.style(type(u"variable"_s), modifier(u"functionScope"_s)), semantic::Local);
    QCOMPARE(
        legend.style(type(u"variable"_s), modifier(u"functionScope"_s) | modifier(u"declaration"_s)),
        semantic::Local | semantic::Declaration
    );
    QCOMPARE(legend.style(type(u"variable"_s), modifier(u"globalScope"_s)), semantic::Global);
    QCOMPARE(legend.style(type(u"variable"_s), modifier(u"classScope"_s)), semantic::Field);
    QCOMPARE(legend.style(type(u"method"_s), modifier(u"virtual"_s)), semantic::VirtualMethod);
    // As Qt Creator shows them: a static function plain, an enumerator as a static member.
    QCOMPARE(legend.style(type(u"method"_s), modifier(u"static"_s)), semantic::Function);
    QCOMPARE(legend.style(type(u"enumMember"_s), modifier(u"readonly"_s)), semantic::StaticMember);
    QCOMPARE(legend.style(type(u"property"_s), modifier(u"static"_s)), semantic::StaticMember);
    QCOMPARE(legend.style(type(u"class"_s), modifier(u"constructorOrDestructor"_s)), semantic::Function);
    QCOMPARE(
        legend.style(type(u"parameter"_s), modifier(u"usedAsMutableReference"_s)),
        semantic::Parameter | semantic::OutputArgument
    );
    QCOMPARE(legend.style(type(u"namespace"_s), 0U), semantic::Namespace);
    // Left to the highlighting.
    QCOMPARE(legend.style(type(u"comment"_s), 0U), std::nullopt);
    QCOMPARE(legend.style(type(u"operator"_s), 0U), std::nullopt);
    // qmlls's own names and its QML types.
    const kode::lsp::SemanticLegend qml{{u"type"_s, u"qmlScopeObjectProperty"_s, u"keyword"_s}, {}, true};
    QCOMPARE(qml.style(0, 0U), semantic::QmlTypeId);
    QCOMPARE(qml.style(1, 0U), semantic::QmlScopeObjectProperty);
    QCOMPARE(qml.style(2, 0U), std::nullopt);
}

void TestLsp::decodesRelativeTokens()
{
    const kode::lsp::SemanticLegend legend{clangdTypes, clangdModifiers, false};
    // "Point p;" then, two lines down, "p" and an operator (no style).
    const QList<quint32> data{
        0, 0, 5, type(u"class"_s),    0,
        0, 6, 1, type(u"variable"_s), modifier(u"functionScope"_s),
        2, 4, 1, type(u"variable"_s), modifier(u"functionScope"_s),
        0, 1, 1, type(u"operator"_s), 0,
    };
    const QList<QList<TextDocument::SemanticToken>> lines{kode::lsp::decodeTokens(data, legend, 3)};
    QCOMPARE(lines.size(), 3);
    QCOMPARE(lines.at(0).size(), 2);
    QCOMPARE(lines.at(0).at(0), (TextDocument::SemanticToken{.column = 0, .length = 5, .style = kode::semantic::Type}));
    QCOMPARE(lines.at(0).at(1).column, 6);
    QVERIFY(lines.at(1).isEmpty());
    QCOMPARE(lines.at(2).size(), 1);
    QCOMPARE(lines.at(2).at(0).column, 4);
}

void TestLsp::appliesTokenEdits()
{
    QList<quint32> data{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    const QJsonArray edits{
        QJsonObject{{u"start"_s, 5}, {u"deleteCount"_s, 5}, {u"data"_s, QJsonArray{60, 70}}},
        QJsonObject{{u"start"_s, 0}, {u"deleteCount"_s, 1}, {u"data"_s, QJsonArray{}}},
    };
    kode::lsp::applyTokenEdits(data, edits);
    QCOMPARE(data, (QList<quint32>{2, 3, 4, 5, 60, 70}));
}

void TestLsp::refinesQmlTokens()
{
    namespace semantic = kode::semantic;
    const kode::TextBuffer buffer{u"Item {\n"
                                  "    id: root\n"
                                  "    property url file: x ? root.width : 0\n"
                                  "    function f() { return g({key: 1}); }\n"
                                  "}\n"_s};
    // As the legend leaves them: variables Local, properties Field, types QmlTypeId.
    const auto token{[](qint32 column, qint32 length, quint32 style) {
        return TextDocument::SemanticToken{.column = column, .length = length, .style = style};
    }};
    QList<QList<TextDocument::SemanticToken>> lines{
        {token(0, 4, semantic::QmlTypeId)},
        {token(4, 2, semantic::Field), token(8, 4, semantic::Local)},
        {token(13, 3, semantic::QmlTypeId),
         token(17, 4, semantic::Field),
         token(27, 4, semantic::Local),
         token(32, 5, semantic::Field)},
        {token(30, 3, semantic::Field)},
        {},
    };
    kode::lsp::refineQmlTokens(lines, buffer);
    QCOMPARE(lines.at(0).at(0).style, quint32{semantic::QmlTypeId});
    // "id:" bound; the id in italics.
    QCOMPARE(lines.at(1).at(0).style, quint32{semantic::Binding});
    QCOMPARE(lines.at(1).at(1).style, quint32{semantic::QmlScopeObjectProperty});
    // A value type plain; the property declared with a value bound; a member read plain, even before ':'.
    QCOMPARE(lines.at(2).at(0).style, quint32{semantic::Plain});
    QCOMPARE(lines.at(2).at(1).style, quint32{semantic::Binding});
    QCOMPARE(lines.at(2).at(2).style, quint32{semantic::QmlScopeObjectProperty});
    QCOMPARE(lines.at(2).at(3).style, quint32{semantic::Plain});
    // A JavaScript object's key: plain.
    QCOMPARE(lines.at(3).at(0).style, quint32{semantic::Plain});
}

void TestLsp::semanticTokensMoveWithEdits()
{
    TextDocument document;
    document.setText(u"int value = other;\nnext"_s);
    document.setSemanticTokens({
        {{.column = 4, .length = 5, .style = 0U}, {.column = 12, .length = 5, .style = 1U}},
        {{.column = 0, .length = 4, .style = 2U}},
    });
    // Before "value": both move; inside "value": it goes, "other" moves.
    document.replace(0, 0, u"  "_s, false, {});
    QCOMPARE(document.semanticTokens(0).at(0).column, 6);
    QCOMPARE(document.semanticTokens(0).at(1).column, 14);
    document.replace(7, 1, u"aa"_s, false, {});
    QCOMPARE(document.semanticTokens(0).size(), 1);
    QCOMPARE(document.semanticTokens(0).at(0).column, 15);
    // A line split: the next line's tokens move down with it.
    document.replace(0, 0, u"\n"_s, false, {});
    QVERIFY(document.semanticTokens(0).isEmpty());
    QVERIFY(document.semanticTokens(1).isEmpty());
    QCOMPARE(document.semanticTokens(2).size(), 1);
    QCOMPARE(document.semanticTokens(2).at(0).style, 2U);
    // New text clears them.
    document.setText(u"x"_s);
    QVERIFY(document.semanticTokens(0).isEmpty());
}

void TestLsp::clangdStylesAType()
{
    const QStringList folders{
        qEnvironmentVariable("PATH").split(u':') +
        QStringList{QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")}
    };
    if (QStandardPaths::findExecutable(QStringLiteral("clangd"), folders).isEmpty()) {
        QSKIP("clangd is not installed");
    }
    const QTemporaryDir folder;
    const QString path{folder.filePath(QStringLiteral("main.cpp"))};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("struct Point { int x; };\nint main() { Point p; return p.x; }\n");
    file.close();

    kode::Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(path)));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders(folders);
    servers.add(&document);
    const TextDocument *const text{document.textDocument()};
    QTRY_VERIFY_WITH_TIMEOUT(!text->semanticTokens(1).isEmpty(), 30000);
    const qsizetype column{text->buffer().line(1).indexOf(u"Point"_s)};
    const QList<TextDocument::SemanticToken> &tokens{text->semanticTokens(1)};
    const auto point{std::ranges::find(tokens, static_cast<qint32>(column), &TextDocument::SemanticToken::column)};
    QVERIFY(point != tokens.cend());
    QCOMPARE(point->style & kode::semantic::categoryMask, static_cast<quint32>(kode::semantic::Type));
    servers.remove(&document);
}

void TestLsp::clangdFixesAnError()
{
    const QStringList folders{
        qEnvironmentVariable("PATH").split(u':') +
        QStringList{QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")}
    };
    if (QStandardPaths::findExecutable(QStringLiteral("clangd"), folders).isEmpty()) {
        QSKIP("clangd is not installed");
    }
    const QTemporaryDir folder;
    const QString path{folder.filePath(QStringLiteral("main.cpp"))};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("int main()\n{\n    int x = 1\n    return x;\n}\n");
    file.close();

    kode::Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(path)));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders(folders);
    servers.add(&document);
    TextDocument *const text{document.textDocument()};
    QTRY_VERIFY_WITH_TIMEOUT(text->errorCount() > 0, 30000);
    const TextDocument::Diagnostic &error{text->diagnostics().first()};
    QVERIFY(error.message.contains(u"fix available: ⌥↩"_s));

    QSignalSpy found{&servers, &kode::lsp::LanguageServers::codeActionsFound};
    const qint32 ticket{servers.requestCodeActions(&document, error.start, error.end)};
    QVERIFY(ticket != 0);
    QTRY_VERIFY_WITH_TIMEOUT(!found.isEmpty(), 30000);
    const QStringList titles{found.first().at(1).toStringList()};
    QVERIFY(!titles.isEmpty());
    servers.applyCodeAction(ticket, 0);
    QCOMPARE(text->text(), u"int main()\n{\n    int x = 1;\n    return x;\n}\n"_s);
    // The server hears of it: the error goes.
    QTRY_VERIFY_WITH_TIMEOUT(text->errorCount() == 0, 30000);
    servers.remove(&document);
}

void TestLsp::clangdReportsAClangTidyCheck()
{
    const QStringList folders{
        qEnvironmentVariable("PATH").split(u':') +
        QStringList{QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")}
    };
    if (QStandardPaths::findExecutable(QStringLiteral("clangd"), folders).isEmpty()) {
        QSKIP("clangd is not installed");
    }
    const auto write{[](const QString &path, QByteArrayView bytes) {
        QFile file{path};
        return file.open(QIODevice::WriteOnly) && file.write(bytes.data(), bytes.size()) == bytes.size();
    }};
    const QByteArray source{"int f(int a)\n{\n    if (a)\n        return 1;\n    return 0;\n}\n"};
    const QTemporaryDir on;
    QVERIFY(write(on.filePath(u".clang-tidy"_s), "Checks: \"-*,readability-braces-around-statements\"\n"));
    QVERIFY(write(on.filePath(u"main.cpp"_s), source));
    const QTemporaryDir off;
    QVERIFY(write(off.filePath(u".clang-tidy"_s), "Checks: \"-*\"\n"));
    QVERIFY(write(off.filePath(u"main.cpp"_s), source));

    kode::Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(on.filePath(u"main.cpp"_s))));
    kode::Document unchecked;
    QVERIFY(unchecked.load(QUrl::fromLocalFile(off.filePath(u"main.cpp"_s))));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders(folders);
    const QSignalSpy published{unchecked.textDocument(), &TextDocument::diagnosticsChanged};
    servers.add(&document);
    servers.add(&unchecked);
    TextDocument *const text{document.textDocument()};
    QTRY_VERIFY_WITH_TIMEOUT(text->warningCount() == 1, 30000);
    const TextDocument::Diagnostic finding{text->diagnostics().first()};
    QCOMPARE(finding.source, u"clang-tidy"_s);
    QCOMPARE(finding.code, u"readability-braces-around-statements"_s);
    QVERIFY(finding.link.contains(u"braces-around-statements"_s));
    QCOMPARE(finding.fixes.size(), 1);

    // An edit above it moves the fix with the text.
    text->replace(0, 0, u"// moved\n"_s, false, {});
    const QList<TextDocument::Change> changes{text->diagnostics().first().fixes.first().changes};
    QCOMPARE(changes.size(), 2);
    text->replaceEach(changes, {});
    QCOMPARE(text->text(), u"// moved\nint f(int a)\n{\n    if (a) {\n        return 1;\n}\n    return 0;\n}\n"_s);

    // The same file where .clang-tidy turns the check off: nothing to say.
    QTRY_VERIFY_WITH_TIMEOUT(!published.isEmpty(), 30000);
    QCOMPARE(unchecked.textDocument()->warningCount(), 0);
    servers.remove(&document);
    servers.remove(&unchecked);
}

namespace
{

// A finding of `code` at [start, end) whose fix puts `text` over [from, from + count).
TextDocument::Diagnostic
finding(const QString &code, qsizetype start, qsizetype from, qsizetype count, const QString &text)
{
    return {
        .message = code + u" here"_s,
        .source = u"clang-tidy"_s,
        .code = code,
        .link = {},
        .fixes = {{.title = code, .changes = {{.range = {.position = from, .count = count}, .text = text}}}},
        .start = start,
        .end = start + 1,
        .severity = TextDocument::Diagnostic::Warning,
    };
}

} // namespace

void TestLsp::fixesApplyAsOneUndoStep()
{
    kode::Document document;
    TextDocument *const text{document.textDocument()};
    text->setText(u"a = 0;\nb = 0;\nc = 1;\n"_s);
    text->setDiagnostics({
        finding(u"use-nullptr"_s, 4, 4, 1, u"nullptr"_s),
        finding(u"use-nullptr"_s, 11, 11, 1, u"nullptr"_s),
        finding(u"magic-numbers"_s, 18, 18, 1, u"one"_s),
    });
    kode::lsp::Fixes fixes;
    fixes.setDocument(&document);
    fixes.setActive(true);
    // Two checks, collapsed; expanded, each with its fixes under it.
    QCOMPARE(fixes.rowCount(), 2);
    fixes.setAllCollapsed(false);
    QCOMPARE(fixes.rowCount(), 5);
    QCOMPARE(fixes.data(fixes.index(0), kode::lsp::Fixes::TitleRole).toString(), u"use-nullptr"_s);
    QCOMPARE(fixes.data(fixes.index(0), kode::lsp::Fixes::CountRole).toInt(), 2);
    QCOMPARE(fixes.data(fixes.index(1), kode::lsp::Fixes::BeforeRole).toString(), u"a = 0;"_s);
    QCOMPARE(fixes.data(fixes.index(1), kode::lsp::Fixes::AfterRole).toString(), u"a = nullptr;"_s);
    QCOMPARE(fixes.data(fixes.index(3), kode::lsp::Fixes::TitleRole).toString(), u"magic-numbers"_s);
    QCOMPARE(fixes.selectedCount(), 3);

    fixes.apply();
    QCOMPARE(text->text(), u"a = nullptr;\nb = nullptr;\nc = one;\n"_s);
    // The fixes made are gone until the server speaks again.
    QCOMPARE(fixes.rowCount(), 0);
    QVERIFY(fixes.loading());
    QVERIFY(text->undo().has_value());
    QCOMPARE(text->text(), u"a = 0;\nb = 0;\nc = 1;\n"_s);
}

void TestLsp::choosesEveryFix()
{
    kode::Document document;
    TextDocument *const text{document.textDocument()};
    text->setText(u"a = 0;\nb = 0;\nc = 1;\n"_s);
    text->setDiagnostics({
        finding(u"use-nullptr"_s, 4, 4, 1, u"nullptr"_s),
        finding(u"use-nullptr"_s, 11, 11, 1, u"nullptr"_s),
        finding(u"magic-numbers"_s, 18, 18, 1, u"one"_s),
    });
    kode::lsp::Fixes fixes;
    fixes.setDocument(&document);
    fixes.setActive(true);
    QCOMPARE(fixes.allChecked(), qint32{Qt::Checked});
    fixes.toggle(0);
    QCOMPARE(fixes.allChecked(), qint32{Qt::PartiallyChecked});
    fixes.setAllChecked(false);
    QCOMPARE(fixes.allChecked(), qint32{Qt::Unchecked});
    QCOMPARE(fixes.selectedCount(), 0);
    QCOMPARE(fixes.data(fixes.index(0), kode::lsp::Fixes::CheckedRole).toInt(), qint32{Qt::Unchecked});
    // Read again: still none.
    fixes.reload();
    QCOMPARE(fixes.selectedCount(), 0);
    fixes.setAllChecked(true);
    QCOMPARE(fixes.selectedCount(), 3);
    QCOMPARE(fixes.allChecked(), qint32{Qt::Checked});
}

void TestLsp::groupsCollapse()
{
    kode::Document document;
    TextDocument *const text{document.textDocument()};
    text->setText(u"a = 0;\nb = 0;\nc = 1;\n"_s);
    text->setDiagnostics({
        finding(u"use-nullptr"_s, 4, 4, 1, u"nullptr"_s),
        finding(u"use-nullptr"_s, 11, 11, 1, u"nullptr"_s),
        finding(u"magic-numbers"_s, 18, 18, 1, u"one"_s),
    });
    kode::lsp::Fixes fixes;
    fixes.setDocument(&document);
    fixes.setActive(true);
    // Collapsed until opened.
    QVERIFY(fixes.allCollapsed());
    QCOMPARE(fixes.rowCount(), 2);
    QVERIFY(fixes.data(fixes.index(0), kode::lsp::Fixes::CollapsedRole).toBool());
    fixes.toggleCollapsed(0);
    QCOMPARE(fixes.rowCount(), 4);
    QVERIFY(!fixes.data(fixes.index(0), kode::lsp::Fixes::CollapsedRole).toBool());
    QCOMPARE(fixes.data(fixes.index(3), kode::lsp::Fixes::TitleRole).toString(), u"magic-numbers"_s);
    // Read again: still open.
    fixes.reload();
    QCOMPARE(fixes.rowCount(), 4);
    fixes.setAllCollapsed(true);
    QVERIFY(fixes.allCollapsed());
    QCOMPARE(fixes.rowCount(), 2);
    fixes.toggleCollapsed(0);
    QCOMPARE(fixes.rowCount(), 4);
    QCOMPARE(fixes.data(fixes.index(2), kode::lsp::Fixes::BeforeRole).toString(), u"b = 0;"_s);
    fixes.setAllCollapsed(true);
    QCOMPARE(fixes.selectedCount(), 3);
    fixes.apply();
    QCOMPARE(text->text(), u"a = nullptr;\nb = nullptr;\nc = one;\n"_s);
}

void TestLsp::lintDiagnosticsMerge()
{
    TextDocument text;
    text.setText(u"int a = 0;\nint b = 0;\n"_s);
    text.setDiagnostics({finding(u"use-nullptr"_s, 8, 8, 1, u"nullptr"_s)});
    text.setLintDiagnostics({
        finding(u"use-nullptr"_s, 8, 8, 1, u"nullptr"_s),
        finding(u"exception-escape"_s, 19, 19, 1, u"x"_s),
    });
    QCOMPARE(text.diagnostics().size(), 2);
    QCOMPARE(text.diagnostics().at(1).code, u"exception-escape"_s);
    // The server's new ones keep the linter's.
    text.setDiagnostics({});
    QCOMPARE(text.diagnostics().size(), 2);
    text.replace(0, 0, u"\n"_s, false, {});
    QCOMPARE(text.diagnostics().at(0).start, 9);
    QCOMPARE(text.lintDiagnostics().at(1).start, 20);
    text.setLintDiagnostics({});
    QVERIFY(text.diagnostics().isEmpty());
}

void TestLsp::quickFixOffersTheLintersFix()
{
    kode::Document document;
    TextDocument *const text{document.textDocument()};
    text->setText(u"a = 0;\n"_s);
    text->setLintDiagnostics({finding(u"use-nullptr"_s, 4, 4, 1, u"nullptr"_s)});
    kode::lsp::LanguageServers servers;
    servers.add(&document);
    QSignalSpy found{&servers, &kode::lsp::LanguageServers::codeActionsFound};
    const qint32 ticket{servers.requestCodeActions(&document, 4, 4)};
    QVERIFY(ticket != 0);
    QTRY_COMPARE(found.count(), 1);
    QCOMPARE(found.first().at(0).toInt(), ticket);
    QCOMPARE(found.first().at(1).toStringList().size(), 1);
    servers.applyCodeAction(ticket, 0);
    QCOMPARE(text->text(), u"a = nullptr;\n"_s);
}

void TestLsp::overlappingFixWaits()
{
    kode::Document document;
    TextDocument *const text{document.textDocument()};
    text->setText(u"value = 0;\n"_s);
    text->setDiagnostics({
        finding(u"rename"_s, 0, 0, 5, u"amount"_s),
        finding(u"retype"_s, 2, 2, 7, u"x = 1"_s),
    });
    kode::lsp::Fixes fixes;
    fixes.setDocument(&document);
    fixes.setActive(true);
    fixes.setAllCollapsed(false);
    QCOMPARE(fixes.selectedCount(), 2);
    QCOMPARE(fixes.overlapping(), 1);
    fixes.apply();
    QCOMPARE(text->text(), u"amount = 0;\n"_s);

    // Without the first, the second fits.
    text->setText(u"value = 0;\n"_s);
    text->setDiagnostics({
        finding(u"rename"_s, 0, 0, 5, u"amount"_s),
        finding(u"retype"_s, 2, 2, 7, u"x = 1"_s),
    });
    fixes.toggle(1);
    QCOMPARE(fixes.selectedCount(), 1);
    QCOMPARE(fixes.overlapping(), 0);
    fixes.apply();
    QCOMPARE(text->text(), u"vax = 1;\n"_s);
}

void TestLsp::checkTurnedOffStaysOff()
{
    kode::Document document;
    TextDocument *const text{document.textDocument()};
    text->setText(u"a = 0;\nb = 1;\n"_s);
    const QList<TextDocument::Diagnostic> findings{
        finding(u"use-nullptr"_s, 4, 4, 1, u"nullptr"_s),
        finding(u"magic-numbers"_s, 11, 11, 1, u"one"_s),
    };
    text->setDiagnostics(findings);
    kode::lsp::Fixes fixes;
    fixes.setDocument(&document);
    fixes.setActive(true);
    // The first group off: its fix too.
    fixes.toggle(0);
    QCOMPARE(fixes.selectedCount(), 1);
    QCOMPARE(fixes.data(fixes.index(0), kode::lsp::Fixes::CheckedRole).toInt(), qint32{Qt::Unchecked});
    // The server publishes again: still off.
    text->setDiagnostics(findings);
    QCOMPARE(fixes.selectedCount(), 1);
    fixes.apply();
    QCOMPARE(text->text(), u"a = 0;\nb = one;\n"_s);
}

void TestLsp::fixesAskedOfAServer()
{
    const QString python{QStandardPaths::findExecutable(u"python3"_s)};
    if (python.isEmpty()) {
        QSKIP("python3 is not installed");
    }
    const QTemporaryDir folder;
    // A stand-in server: two problems on open; for codeAction, a quick fix, a
    // quick fix that is a command (its edit sent as workspace/applyEdit), a
    // "fix all" and a bare command (left to Quick Fix).
    const QString server{folder.filePath(u"server.py"_s)};
    QFile script{server};
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.write(R"(import json, sys
def read():
    length = 0
    while True:
        line = sys.stdin.buffer.readline()
        if not line:
            sys.exit(0)
        if line in (b"\r\n", b"\n"):
            break
        if line.lower().startswith(b"content-length:"):
            length = int(line.split(b":")[1])
    return json.loads(sys.stdin.buffer.read(length))
def send(message):
    body = json.dumps(message).encode()
    sys.stdout.buffer.write(b"Content-Length: %d\r\n\r\n" % len(body) + body)
    sys.stdout.buffer.flush()
def span(line, start, end):
    return {"start": {"line": line, "character": start}, "end": {"line": line, "character": end}}
problem = {"range": span(0, 0, 4), "severity": 2, "source": "lint", "code": "rule-a", "message": "Say done"}
other = {"range": span(0, 5, 8), "severity": 2, "source": "lint", "code": "rule-b", "message": "Say two"}
uri = None
while True:
    message = read()
    method = message.get("method")
    if method is None:
        continue
    if method == "initialize":
        send({"jsonrpc": "2.0", "id": message["id"], "result": {"capabilities": {"textDocumentSync": 1, "codeActionProvider": True}}})
    elif method == "textDocument/didOpen":
        document = message["params"]["textDocument"]
        uri = document["uri"]
        send({"jsonrpc": "2.0", "method": "textDocument/publishDiagnostics", "params": {"uri": uri, "version": document["version"], "diagnostics": [problem, other]}})
    elif method == "textDocument/codeAction":
        uri = message["params"]["textDocument"]["uri"]
        send({"jsonrpc": "2.0", "id": message["id"], "result": [
            {"title": "Say done", "kind": "quickfix", "diagnostics": [problem], "edit": {"changes": {uri: [{"range": span(0, 0, 4), "newText": "done"}], uri.rsplit("/", 1)[0] + "/header.txt": [{"range": span(0, 0, 0), "newText": "// done\n"}]}}},
            {"title": "Say two", "kind": "quickfix", "diagnostics": [other], "command": {"title": "Say two", "command": "sayTwo", "arguments": [uri]}},
            {"title": "Fix all", "kind": "source.fixAll", "edit": {"changes": {uri: [{"range": span(1, 0, 5), "newText": "now"}]}}},
            {"title": "Run it", "command": "run"},
        ]})
    elif method == "workspace/executeCommand":
        send({"jsonrpc": "2.0", "id": message["id"], "result": None})
        send({"jsonrpc": "2.0", "id": 900, "method": "workspace/applyEdit", "params": {"edit": {"changes": {uri: [{"range": span(0, 5, 8), "newText": "two"}]}}}})
    elif method == "exit":
        sys.exit(0)
    elif "id" in message:
        send({"jsonrpc": "2.0", "id": message["id"], "result": None})
)");
    script.close();
    const QString path{folder.filePath(u"notes.txt"_s)};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("todo one\nlater\n");
    file.close();
    // The other file the first fix changes, not open: opened to be edited.
    QFile other{folder.filePath(u"header.txt"_s)};
    QVERIFY(other.open(QIODevice::WriteOnly));
    other.write("int a;\n");
    other.close();
    kode::Document header;

    kode::lsp::LanguageServers servers;
    servers.setCustomServers({QVariantMap{
        {u"syntax"_s, u"Dockerfile"_s},
        {u"command"_s, python + u" "_s + server},
        {u"languageId"_s, u"plaintext"_s},
    }});
    servers.setOpener([&header](const QUrl &url) {
        return url.fileName() == u"header.txt"_s && header.load(url) ? &header : nullptr;
    });
    kode::Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(path)));
    document.textDocument()->setSyntax(u"Dockerfile"_s);
    servers.add(&document);
    TextDocument *const text{document.textDocument()};
    QTRY_VERIFY_WITH_TIMEOUT(text->diagnostics().size() == 2, 30000);
    QVERIFY(text->diagnostics().first().fixes.isEmpty());

    kode::lsp::Fixes fixes;
    fixes.setServers(&servers);
    fixes.setDocument(&document);
    fixes.setActive(true);
    QVERIFY(fixes.loading());
    QTRY_VERIFY_WITH_TIMEOUT(!fixes.loading(), 30000);
    // Three groups of one: each problem's check, then "fix all".
    fixes.setAllCollapsed(false);
    QCOMPARE(fixes.rowCount(), 6);
    QCOMPARE(fixes.data(fixes.index(0), kode::lsp::Fixes::TitleRole).toString(), u"rule-a"_s);
    QCOMPARE(fixes.data(fixes.index(1), kode::lsp::Fixes::TitleRole).toString(), u"Say done"_s);
    QCOMPARE(fixes.data(fixes.index(2), kode::lsp::Fixes::TitleRole).toString(), u"rule-b"_s);
    QCOMPARE(fixes.data(fixes.index(3), kode::lsp::Fixes::TitleRole).toString(), u"Say two"_s);
    QCOMPARE(fixes.data(fixes.index(4), kode::lsp::Fixes::TitleRole).toString(), u"Fix all auto-fixable problems"_s);
    // The command waits for a pass of its own.
    QCOMPARE(fixes.overlapping(), 1);
    fixes.apply();
    QCOMPARE(text->text(), u"done one\nnow\n"_s);
    QTRY_COMPARE_WITH_TIMEOUT(header.textDocument()->text(), u"// done\nint a;\n"_s, 10000);
    QVERIFY(header.textDocument()->modified());
    QVERIFY(text->undo().has_value());
    QCOMPARE(text->text(), u"todo one\nlater\n"_s);

    // Alone: the server runs it and sends its edit.
    fixes.reload();
    QTRY_VERIFY_WITH_TIMEOUT(!fixes.loading() && fixes.rowCount() == 6, 30000);
    fixes.toggle(0);
    fixes.toggle(4);
    QCOMPARE(fixes.selectedCount(), 1);
    QCOMPARE(fixes.overlapping(), 0);
    fixes.apply();
    QTRY_COMPARE_WITH_TIMEOUT(text->text(), u"todo two\nlater\n"_s, 30000);
    servers.remove(&document);
}

void TestLsp::clangdFixesTwoChecksAtOnce()
{
    const QStringList folders{
        qEnvironmentVariable("PATH").split(u':') +
        QStringList{QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")}
    };
    if (QStandardPaths::findExecutable(QStringLiteral("clangd"), folders).isEmpty()) {
        QSKIP("clangd is not installed");
    }
    const QTemporaryDir folder;
    QFile tidy{folder.filePath(u".clang-tidy"_s)};
    QVERIFY(tidy.open(QIODevice::WriteOnly));
    tidy.write("Checks: \"-*,readability-braces-around-statements,modernize-use-nullptr\"\n");
    tidy.close();
    QFile file{folder.filePath(u"main.cpp"_s)};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("int *f(int a)\n{\n    if (a)\n        return 0;\n    return 0;\n}\n");
    file.close();

    kode::Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(file.fileName())));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders(folders);
    servers.add(&document);
    TextDocument *const text{document.textDocument()};
    QTRY_VERIFY_WITH_TIMEOUT(text->diagnostics().size() == 3, 30000);

    kode::lsp::Fixes fixes;
    fixes.setServers(&servers);
    fixes.setDocument(&document);
    fixes.setActive(true);
    QCOMPARE(fixes.selectedCount(), 3);
    QCOMPARE(fixes.overlapping(), 0);
    fixes.apply();
    QCOMPARE(text->text(), u"int *f(int a)\n{\n    if (a) {\n        return nullptr;\n}\n    return nullptr;\n}\n"_s);
    // Published again: nothing left to fix.
    QTRY_VERIFY_WITH_TIMEOUT(!fixes.loading(), 30000);
    QCOMPARE(fixes.fixCount(), 0);
    servers.remove(&document);
}

// /etc/os-release as distributions ship it: by ID, else by ID_LIKE.
void TestLsp::tellsAHostsDistribution()
{
    using kode::lsp::Distro;
    using kode::lsp::distroOf;
    QCOMPARE(distroOf("PRETTY_NAME=\"Ubuntu 24.04 LTS\"\nID=ubuntu\nID_LIKE=debian\n"), Distro::Debian);
    QCOMPARE(distroOf("NAME=\"KDE neon\"\nID=neon\nID_LIKE=\"ubuntu debian\"\n"), Distro::Debian);
    QCOMPARE(distroOf("NAME=\"Linux Mint\"\nID=linuxmint\nID_LIKE=\"ubuntu debian\"\n"), Distro::Debian);
    QCOMPARE(distroOf("ID=fedora\nVERSION_ID=41\n"), Distro::Fedora);
    QCOMPARE(distroOf("ID=\"rocky\"\nID_LIKE=\"rhel centos fedora\"\n"), Distro::Fedora);
    QCOMPARE(distroOf("ID=endeavouros\nID_LIKE=arch\n"), Distro::Arch);
    QCOMPARE(distroOf("ID=arch\n"), Distro::Arch);
    QCOMPARE(distroOf("ID=\"opensuse-tumbleweed\"\nID_LIKE=\"opensuse suse\"\n"), Distro::Suse);
    QCOMPARE(distroOf("ID=alpine\nVERSION_ID=3.20.0\n"), Distro::Alpine);
    QCOMPARE(distroOf("ID=nixos\n"), Distro::Unknown);
    QCOMPARE(distroOf({}), Distro::Unknown);
    // A key that only starts like ID.
    QCOMPARE(distroOf("IDENTITY=ubuntu\n"), Distro::Unknown);
}

// The family's package where it has one, else the command for any; the host's architecture in a download.
void TestLsp::installsForAHostsDistribution()
{
    using kode::lsp::Distro;
    using kode::lsp::installCommand;
    const kode::lsp::LinuxPackages clangd{
        .debian = QLatin1StringView{"clangd"},
        .fedora = QLatin1StringView{"clang-tools-extra"},
        .arch = QLatin1StringView{"clang"},
        .suse = {},
        .alpine = QLatin1StringView{"clang-extra-tools"},
        .any = {},
    };
    QCOMPARE(installCommand(clangd, Distro::Debian, u"x86_64"), QStringLiteral("sudo apt install -y clangd"));
    QCOMPARE(
        installCommand(clangd, Distro::Fedora, u"x86_64"),
        QStringLiteral("sudo dnf install -y clang-tools-extra")
    );
    QCOMPARE(installCommand(clangd, Distro::Arch, u"x86_64"), QStringLiteral("sudo pacman -S --needed clang"));
    QCOMPARE(installCommand(clangd, Distro::Alpine, u"x86_64"), QStringLiteral("sudo apk add clang-extra-tools"));
    QVERIFY(installCommand(clangd, Distro::Suse, u"x86_64").isEmpty());
    const kode::lsp::LinuxPackages marksman{
        .debian = {},
        .fedora = {},
        .arch = {},
        .suse = {},
        .alpine = {},
        .any = QLatin1StringView{"get marksman-linux-{arch}"}
    };
    QCOMPARE(installCommand(marksman, Distro::Debian, u"x86_64"), QStringLiteral("get marksman-linux-x64"));
    QCOMPARE(installCommand(marksman, Distro::Unknown, u"arm64"), QStringLiteral("get marksman-linux-arm64"));
    QCOMPARE(installCommand(marksman, Distro::Unknown, u"aarch64"), QStringLiteral("get marksman-linux-arm64"));
}

QTEST_GUILESS_MAIN(TestLsp)
