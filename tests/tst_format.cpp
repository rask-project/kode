#include "tst_format.h"

#include "Document.h"
#include "Formatters.h"
#include "LanguageServers.h"
#include "TextDiff.h"
#include "TextDocument.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>

using kode::Document;
using kode::TextBuffer;
using kode::TextDocument;
using kode::format::Formatters;
using kode::format::textDiff;
using namespace Qt::StringLiterals;

namespace
{

QString applied(QString text, const QList<TextDocument::Change> &changes)
{
    // From the last: each position is in the text before any change.
    for (qsizetype i{changes.size() - 1}; i >= 0; --i) {
        const TextDocument::Change &change{changes.at(i)};
        text.replace(change.range.position, change.range.count, change.text);
    }
    return text;
}

bool apart(const QList<TextDocument::Change> &changes)
{
    return std::ranges::adjacent_find(changes, [](const TextDocument::Change &a, const TextDocument::Change &b) {
               return a.range.position + a.range.count > b.range.position;
           }) == changes.cend();
}

QString randomText(QRandomGenerator &random, qint32 lines)
{
    const QStringList words{u"int"_s, u"a"_s, u"{"_s, u"}"_s, u"  "_s, u"return"_s, u"日é"_s, u";"_s};
    QString text;
    for (qint32 line{0}; line < lines; ++line) {
        const qint32 count{random.bounded(0, 5)};
        for (qint32 word{0}; word < count; ++word) {
            text.append(words.at(random.bounded(static_cast<qint32>(words.size()))));
        }
        text.append(u'\n');
    }
    if (random.bounded(2) == 0) {
        text.chop(1);
    }
    return text;
}

// A few lines changed, added and removed.
QString edited(QRandomGenerator &random, const QString &text)
{
    QStringList lines{text.split(u'\n')};
    const qint32 edits{random.bounded(1, 8)};
    for (qint32 edit{0}; edit < edits; ++edit) {
        const auto at{static_cast<qsizetype>(random.bounded(static_cast<qint32>(lines.size()) + 1))};
        switch (random.bounded(3)) {
        case 0:
            lines.insert(at, u"new line %1"_s.arg(edit));
            break;
        case 1:
            if (at < lines.size()) {
                lines.removeAt(at);
            }
            break;
        default:
            if (at < lines.size()) {
                lines[at].prepend(u"    "_s);
            }
            break;
        }
    }
    return lines.join(u'\n');
}

void writeScript(const QString &path, const QString &body)
{
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(u"#!/bin/sh\n%1\n"_s.arg(body).toUtf8());
    file.close();
    QVERIFY(file.setPermissions(file.permissions() | QFileDevice::ExeOwner));
}

// A document of `syntax` holding `text`, untitled.
void fill(Document &document, const QString &syntax, const QString &text)
{
    document.textDocument()->setText(text);
    document.textDocument()->setSyntax(syntax);
}

struct Setup {
    kode::lsp::LanguageServers servers;
    Formatters formatters{servers};
};

void prepare(Setup &setup, const QString &bin)
{
    setup.servers.setEnabled(false);
    setup.servers.setSearchFolders({bin});
    setup.formatters.detect();
}

} // namespace

void TestFormat::initTestCase()
{
    QVERIFY(m_bin.isValid());
    // Go's formatter, as told by KODE_TEST_FORMAT.
    writeScript(m_bin.filePath(u"gofmt"_s), uR"(case "$KODE_TEST_FORMAT" in
upper) tr a-z A-Z ;;
fail) cat >/dev/null; echo "bad input at 1:1" >&2; exit 3 ;;
slow) sleep 1; tr a-z A-Z ;;
hang) sleep 30 ;;
*) cat ;;
esac)"_s);
    writeScript(m_bin.filePath(u"my-formatter"_s), u"cat >/dev/null; echo \"custom $1\""_s);
    // Python's two: each writes its name.
    writeScript(m_bin.filePath(u"ruff"_s), u"cat >/dev/null; echo \"ruff $*\""_s);
    // CMake's: writes its arguments.
    writeScript(m_bin.filePath(u"gersemi"_s), u"cat >/dev/null; echo \"$*\""_s);
    writeScript(m_bin.filePath(u"black"_s), u"cat >/dev/null; echo black"_s);
    const QString clangFormat{QStandardPaths::findExecutable(
        u"clang-format"_s,
        {u"/opt/homebrew/opt/llvm/bin"_s, u"/opt/homebrew/bin"_s, u"/usr/local/bin"_s}
    )};
    if (!clangFormat.isEmpty()) {
        QVERIFY(QFile::link(clangFormat, m_bin.filePath(u"clang-format"_s)));
    }
}

void TestFormat::diffOfTheSameIsEmpty()
{
    QVERIFY(textDiff(u"a\nb\n", u"a\nb\n").isEmpty());
    QVERIFY(textDiff(u"", u"").isEmpty());
}

void TestFormat::diffNarrowsToCharacters()
{
    const QString before{u"int main(){\nint a=1;\nreturn a;}\n"_s};
    const QString after{u"int main(){\n    int a = 1;\nreturn a;}\n"_s};
    const QList<TextDocument::Change> changes{textDiff(before, after)};
    QCOMPARE(applied(before, changes), after);
    // The lines around it stay, and the end of its own ("1;\n").
    QCOMPARE(changes.size(), 1);
    QCOMPARE(changes.first().range.position, before.indexOf(u"int a"_s));
    QCOMPARE(changes.first().range.count, u"int a="_s.size());
    QCOMPARE(changes.first().text, u"    int a = "_s);
}

void TestFormat::lineDiffFindsTheRuns()
{
    using kode::format::lineDiff;
    QVERIFY(lineDiff(u"a\nb\n", u"a\nb\n").isEmpty());
    // A line changed, one inserted.
    const QList<kode::format::LineChange> changed{lineDiff(u"a\nb\nc\nd\n", u"a\nB\nc\nx\nd\n")};
    QCOMPARE(changed.size(), 2);
    QCOMPARE(changed.at(0).before, 1);
    QCOMPARE(changed.at(0).beforeCount, 1);
    QCOMPARE(changed.at(0).after, 1);
    QCOMPARE(changed.at(0).afterCount, 1);
    QCOMPARE(changed.at(1).before, 3);
    QCOMPARE(changed.at(1).beforeCount, 0);
    QCOMPARE(changed.at(1).after, 3);
    QCOMPARE(changed.at(1).afterCount, 1);
    // One removed, and the last.
    const QList<kode::format::LineChange> removed{lineDiff(u"a\nb\nc\nd\n", u"a\nc\n")};
    QCOMPARE(removed.size(), 2);
    QCOMPARE(removed.at(0).before, 1);
    QCOMPARE(removed.at(0).beforeCount, 1);
    QCOMPARE(removed.at(0).afterCount, 0);
    QCOMPARE(removed.at(1).before, 3);
    QCOMPARE(removed.at(1).after, 2);
    QCOMPARE(removed.at(1).afterCount, 0);
}

void TestFormat::randomDiffsRebuildTheText()
{
    QRandomGenerator random{20261129U};
    for (qint32 round{0}; round < 500; ++round) {
        const QString before{randomText(random, random.bounded(0, 40))};
        const QString after{
            random.bounded(4) == 0 ? randomText(random, random.bounded(0, 40)) : edited(random, before)
        };
        const QList<TextDocument::Change> changes{textDiff(before, after)};
        QVERIFY(apart(changes));
        QCOMPARE(applied(before, changes), after);
    }
}

void TestFormat::tooManyEditsStillRebuildTheText()
{
    QRandomGenerator random{7U};
    for (qint32 round{0}; round < 50; ++round) {
        const QString before{randomText(random, 60)};
        const QString after{randomText(random, 60)};
        const QList<TextDocument::Change> changes{textDiff(before, after, 3)};
        QVERIFY(apart(changes));
        QCOMPARE(applied(before, changes), after);
    }
}

void TestFormat::formatsAsOneUndoStep()
{
    qputenv("KODE_TEST_FORMAT", "upper");
    Setup setup;
    prepare(setup, m_bin.path());
    QVERIFY(setup.formatters.syntaxes().contains(u"Go"_s));
    Document document;
    fill(document, u"Go"_s, u"package main\nfunc f() {}\n"_s);
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(formatted.wait());
    TextDocument &text{*document.textDocument()};
    QCOMPARE(text.text(), u"PACKAGE MAIN\nFUNC F() {}\n"_s);
    QVERIFY(text.undo().has_value());
    QCOMPARE(text.text(), u"package main\nfunc f() {}\n"_s);
    QVERIFY(!text.canUndo());
}

void TestFormat::unchangedOutputMakesNoUndoStep()
{
    qputenv("KODE_TEST_FORMAT", "same");
    Setup setup;
    prepare(setup, m_bin.path());
    Document document;
    fill(document, u"Go"_s, u"package main\n"_s);
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(formatted.wait());
    QVERIFY(!document.textDocument()->canUndo());
}

void TestFormat::failureKeepsTheText()
{
    qputenv("KODE_TEST_FORMAT", "fail");
    Setup setup;
    prepare(setup, m_bin.path());
    Document document;
    fill(document, u"Go"_s, u"package main\n"_s);
    QSignalSpy failed{&setup.formatters, &Formatters::formatFailed};
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(failed.wait());
    QCOMPARE(failed.first().at(1).toString(), u"gofmt: bad input at 1:1"_s);
    QCOMPARE(document.textDocument()->text(), u"package main\n"_s);
}

void TestFormat::editWhileFormattingDropsTheResult()
{
    qputenv("KODE_TEST_FORMAT", "slow");
    Setup setup;
    prepare(setup, m_bin.path());
    Document document;
    fill(document, u"Go"_s, u"package main\n"_s);
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QTest::qWait(200);
    document.textDocument()->replace(0, 0, u"// x\n"_s, false, {});
    QVERIFY(formatted.wait(5000));
    QCOMPARE(document.textDocument()->text(), u"// x\npackage main\n"_s);
}

void TestFormat::slowFormatterTimesOut()
{
    qputenv("KODE_TEST_FORMAT", "hang");
    Setup setup;
    prepare(setup, m_bin.path());
    Document document;
    fill(document, u"Go"_s, u"package main\n"_s);
    QSignalSpy failed{&setup.formatters, &Formatters::formatFailed};
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(failed.wait(8000));
    QVERIFY(failed.first().at(1).toString().startsWith(u"gofmt: "_s));
    QCOMPARE(document.textDocument()->text(), u"package main\n"_s);
}

void TestFormat::projectConfigurationChooses()
{
    Setup setup;
    prepare(setup, m_bin.path());
    QTemporaryDir project;
    QVERIFY(QDir{project.path()}.mkpath(u"src"_s));
    const auto formatWith{[&setup](const QString &file) {
        QFile source{file};
        if (!source.open(QIODevice::WriteOnly)) {
            return QString{};
        }
        source.write("x = 1\n");
        source.close();
        Document document;
        if (!document.load(QUrl::fromLocalFile(file))) {
            return QString{};
        }
        document.textDocument()->setSyntax(u"Python"_s);
        QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
        if (!setup.formatters.format(&document, 0, 0) || !formatted.wait()) {
            return QString{};
        }
        return document.textDocument()->text();
    }};
    const QString file{project.filePath(u"src/a.py"_s)};
    const auto named{[&formatWith](const QString &file) { return formatWith(file).section(u' ', 0, 0).trimmed(); }};
    // None: the first of the table.
    QCOMPARE(named(file), u"ruff"_s);
    QFile pyproject{project.filePath(u"pyproject.toml"_s)};
    QVERIFY(pyproject.open(QIODevice::WriteOnly));
    pyproject.write("[project]\nname = \"x\"\n\n[tool.black]\nline-length = 100\n");
    pyproject.close();
    QCOMPARE(named(file), u"black"_s);
    // A nearer one wins.
    QFile ruff{project.filePath(u"src/ruff.toml"_s)};
    QVERIFY(ruff.open(QIODevice::WriteOnly));
    ruff.close();
    QCOMPARE(named(file), u"ruff"_s);
}

void TestFormat::nothingFormatsWithoutAFormatter()
{
    Setup setup;
    prepare(setup, m_bin.path());
    Document document;
    fill(document, u"Dockerfile"_s, u"FROM alpine\n"_s);
    QCOMPARE(document.textDocument()->syntax(), u"Dockerfile"_s);
    QVERIFY(!setup.formatters.format(&document, 0, 0));
    QVERIFY(!setup.formatters.format(nullptr, 0, 0));
}

void TestFormat::largeTextDoesNotBlock()
{
    qputenv("KODE_TEST_FORMAT", "upper");
    Setup setup;
    prepare(setup, m_bin.path());
    QString text;
    const QString line{u"func f(a int, b string) { return a + len(b) } // a comment\n"_s};
    while (text.size() < 10 * 1024 * 1024) {
        text.append(line);
    }
    Document document;
    fill(document, u"Go"_s, text);
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QElapsedTimer clock;
    clock.start();
    QVERIFY(setup.formatters.format(&document, 0, 0));
    const qint64 call{clock.elapsed()};
    // The longest the event loop waited while it ran.
    qint64 longest{0};
    qint64 last{clock.elapsed()};
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, [&clock, &longest, &last]() {
        longest = std::max(longest, clock.elapsed() - last);
        last = clock.elapsed();
    });
    tick.start(5);
    QVERIFY(formatted.wait(30000));
    qInfo("format() %lld ms, longest stall %lld ms, in all %lld ms", call, longest, clock.elapsed());
    QVERIFY(call < 50);
    QCOMPARE(document.textDocument()->text(), text.toUpper());
}

void TestFormat::clangFormatUsesTheProjectStyle()
{
    if (!QFileInfo::exists(m_bin.filePath(u"clang-format"_s))) {
        QSKIP("clang-format is not installed");
    }
    Setup setup;
    prepare(setup, m_bin.path());
    QTemporaryDir project;
    QFile style{project.filePath(u".clang-format"_s)};
    QVERIFY(style.open(QIODevice::WriteOnly));
    style.write("BasedOnStyle: LLVM\nIndentWidth: 4\n");
    style.close();
    const QString path{project.filePath(u"a.cpp"_s)};
    QFile source{path};
    QVERIFY(source.open(QIODevice::WriteOnly));
    source.write("int f(){\nreturn 1;}\nint  g( ){return 2;}\n");
    source.close();
    Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(path)));
    document.textDocument()->setSyntax(u"C++"_s);
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QSignalSpy failed{&setup.formatters, &Formatters::formatFailed};
    // The last line only (a range): f() stays as it is.
    const TextDocument &text{*document.textDocument()};
    const auto start{static_cast<qint64>(text.text().indexOf(u"int  g"_s))};
    QVERIFY(setup.formatters.format(&document, start, text.length()));
    QVERIFY2(formatted.wait(), qPrintable(failed.isEmpty() ? QString{} : failed.first().at(1).toString()));
    QCOMPARE(text.text(), u"int f(){\nreturn 1;}\nint g() { return 2; }\n"_s);
    // All of it, with the project's indentation.
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(formatted.wait());
    QCOMPARE(text.text(), u"int f() { return 1; }\nint g() { return 2; }\n"_s);
}

void TestFormat::customReplacesTheTable()
{
    qputenv("KODE_TEST_FORMAT", "upper");
    Setup setup;
    prepare(setup, m_bin.path());
    setup.formatters.setCustomFormatters({QVariantMap{
        {u"syntax"_s, u"Go"_s},
        {u"command"_s, u"my-formatter \"an argument\""_s},
    }});
    QCOMPARE(setup.formatters.custom().first().toMap().value(u"path"_s), m_bin.filePath(u"my-formatter"_s));
    Document document;
    fill(document, u"Go"_s, u"package main\n"_s);
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(formatted.wait());
    QCOMPARE(document.textDocument()->text(), u"custom an argument\n"_s);
    // Removed: the table's again.
    setup.formatters.setCustomFormatters({});
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(formatted.wait());
    QCOMPARE(document.textDocument()->text(), u"CUSTOM AN ARGUMENT\n"_s);
}

void TestFormat::aPluginFormatterTakesAfterTheUsers()
{
    Setup setup;
    prepare(setup, m_bin.path());
    setup.formatters.setPluginFormatters({QVariantMap{
        {u"syntax"_s, u"Go"_s},
        {u"command"_s, u"my-formatter \"an argument\""_s},
    }});
    QCOMPARE(setup.formatters.pluginFormatters().first().toMap().value(u"path"_s), m_bin.filePath(u"my-formatter"_s));
    Document document;
    fill(document, u"Go"_s, u"package main\n"_s);
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(formatted.wait());
    QCOMPARE(document.textDocument()->text(), u"custom an argument\n"_s);
    // The user's own takes its place.
    setup.formatters.setCustomFormatters({
        QVariantMap{{u"syntax"_s, u"Go"_s}, {u"command"_s, u"my-formatter \"user\""_s}},
    });
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(formatted.wait());
    QCOMPARE(document.textDocument()->text(), u"custom user\n"_s);
    // Removed: the plugin's again.
    setup.formatters.setCustomFormatters({});
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(formatted.wait());
    QCOMPARE(document.textDocument()->text(), u"custom an argument\n"_s);
}

void TestFormat::missingCustomFormatterFails()
{
    Setup setup;
    prepare(setup, m_bin.path());
    setup.formatters.setCustomFormatters({QVariantMap{{u"syntax"_s, u"Go"_s}, {u"command"_s, u"no-such-formatter"_s}}});
    QVERIFY(setup.formatters.custom().first().toMap().value(u"path"_s).toString().isEmpty());
    Document document;
    fill(document, u"Go"_s, u"package main\n"_s);
    QSignalSpy failed{&setup.formatters, &Formatters::formatFailed};
    // Not the table's in its place: the user asked for this one.
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(failed.wait());
    QVERIFY(failed.first().at(1).toString().startsWith(u"no-such-formatter: "_s));
    QCOMPARE(document.textDocument()->text(), u"package main\n"_s);
}

void TestFormat::serverFormatsWhereNoFormatterDoes()
{
    const QString clangd{QStandardPaths::findExecutable(
        u"clangd"_s,
        {u"/opt/homebrew/opt/llvm/bin"_s, u"/opt/homebrew/bin"_s, u"/usr/local/bin"_s}
    )};
    if (clangd.isEmpty()) {
        QSKIP("clangd is not installed");
    }
    QTemporaryDir project;
    QFile style{project.filePath(u".clang-format"_s)};
    QVERIFY(style.open(QIODevice::WriteOnly));
    style.write("BasedOnStyle: LLVM\nIndentWidth: 4\nAllowShortFunctionsOnASingleLine: None\n");
    style.close();
    const QString path{project.filePath(u"a.cpp"_s)};
    QFile source{path};
    QVERIFY(source.open(QIODevice::WriteOnly));
    source.write("int f(){return 1;}\n");
    source.close();
    // clangd as the server of a syntax without a formatter in the table.
    kode::lsp::LanguageServers servers;
    servers.setCustomServers({QVariantMap{
        {u"syntax"_s, u"Dockerfile"_s},
        {u"command"_s, clangd},
        {u"languageId"_s, u"cpp"_s},
    }});
    Formatters formatters{servers};
    Document document;
    QVERIFY(document.load(QUrl::fromLocalFile(path)));
    document.textDocument()->setSyntax(u"Dockerfile"_s);
    QCOMPARE(document.textDocument()->syntax(), u"Dockerfile"_s);
    servers.add(&document);
    QTRY_VERIFY_WITH_TIMEOUT(document.textDocument()->languageServerFormats(), 30000);
    QSignalSpy formatted{&formatters, &Formatters::formatted};
    QSignalSpy failed{&formatters, &Formatters::formatFailed};
    QVERIFY(formatters.format(&document, 0, 0));
    QVERIFY2(formatted.wait(30000), qPrintable(failed.isEmpty() ? QString{} : failed.first().at(1).toString()));
    QCOMPARE(document.textDocument()->text(), u"int f() {\n    return 1;\n}\n"_s);
    QVERIFY(document.textDocument()->undo().has_value());
    QCOMPARE(document.textDocument()->text(), u"int f(){return 1;}\n"_s);
    servers.remove(&document);
}

namespace
{

// A file of `text` in `folder`, loaded as `syntax`.
bool open(Document &document, const QString &path, const QByteArray &text, const QString &syntax)
{
    QFile file{path};
    if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size()) {
        return false;
    }
    file.close();
    if (!document.load(QUrl::fromLocalFile(path))) {
        return false;
    }
    document.textDocument()->setSyntax(syntax);
    return true;
}

// A stand-in language server that formats (its first line upper-cased) `delay` seconds after it is asked.
QString writeSlowServer(const QTemporaryDir &folder)
{
    const QString path{folder.filePath(u"server.py"_s)};
    QFile script{path};
    if (!script.open(QIODevice::WriteOnly)) {
        return {};
    }
    script.write(R"(import json, sys, time
delay = float(sys.argv[1])
texts = {}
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
while True:
    message = read()
    method = message.get("method")
    params = message.get("params", {})
    if method == "initialize":
        send({"jsonrpc": "2.0", "id": message["id"], "result": {"capabilities": {"textDocumentSync": 1, "documentFormattingProvider": True}}})
    elif method == "textDocument/didOpen":
        texts[params["textDocument"]["uri"]] = params["textDocument"]["text"]
    elif method == "textDocument/didChange":
        texts[params["textDocument"]["uri"]] = params["contentChanges"][-1]["text"]
    elif method == "textDocument/formatting":
        first = texts[params["textDocument"]["uri"]].split("\n")[0]
        time.sleep(delay)
        end = {"line": 0, "character": len(first)}
        send({"jsonrpc": "2.0", "id": message["id"], "result": [{"range": {"start": {"line": 0, "character": 0}, "end": end}, "newText": first.upper()}]})
    elif method == "exit":
        sys.exit(0)
    elif "id" in message:
        send({"jsonrpc": "2.0", "id": message["id"], "result": None})
)");
    return path;
}

// `document` on the stand-in server, answering after `delay` seconds; false without python3.
bool onSlowServer(Setup &setup, const QTemporaryDir &folder, Document &document, const QString &delay)
{
    const QString python{QStandardPaths::findExecutable(u"python3"_s)};
    if (python.isEmpty()) {
        return false;
    }
    setup.servers.setCustomServers({QVariantMap{
        {u"syntax"_s, u"Dockerfile"_s},
        {u"command"_s, python + u" "_s + writeSlowServer(folder) + u" "_s + delay},
        {u"languageId"_s, u"dockerfile"_s},
    }});
    setup.servers.setEnabled(true);
    if (!open(document, folder.filePath(u"Dockerfile"_s), "from alpine\n", u"Dockerfile"_s)) {
        return false;
    }
    setup.servers.add(&document);
    return QTest::qWaitFor([&document] { return document.textDocument()->languageServerFormats(); }, 30000);
}

// Replaces line `line`'s text (0-based) with `text`.
void editLine(TextDocument &document, qsizetype line, const QString &text)
{
    const TextBuffer &buffer{document.buffer()};
    document.replace(buffer.lineStart(line), buffer.lineLength(line), text, false, {});
}

} // namespace

void TestFormat::editedLinesFormatOnlyThem()
{
    if (!QFileInfo::exists(m_bin.filePath(u"clang-format"_s))) {
        QSKIP("clang-format is not installed");
    }
    Setup setup;
    prepare(setup, m_bin.path());
    QTemporaryDir project;
    Document document;
    QVERIFY(open(document, project.filePath(u"a.cpp"_s), "int  a;\nint  b;\nint  c;\nint  d;\n", u"C++"_s));
    TextDocument &text{*document.textDocument()};
    editLine(text, 1, u"int  bb;"_s);
    editLine(text, 3, u"int  dd;"_s);
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QVERIFY(setup.formatters.formatEdited(&document));
    QVERIFY(formatted.wait());
    QCOMPARE(text.text(), u"int  a;\nint bb;\nint  c;\nint dd;\n"_s);
}

void TestFormat::editedLinesWithoutARangeFormatAll()
{
    qputenv("KODE_TEST_FORMAT", "upper");
    Setup setup;
    prepare(setup, m_bin.path());
    QTemporaryDir project;
    Document document;
    QVERIFY(open(document, project.filePath(u"a.go"_s), "package main\nfunc f() {}\n", u"Go"_s));
    QVERIFY(!setup.formatters.formatEdited(&document));
    editLine(*document.textDocument(), 1, u"func g() {}"_s);
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QVERIFY(setup.formatters.formatEdited(&document));
    QVERIFY(formatted.wait());
    QCOMPARE(document.textDocument()->text(), u"PACKAGE MAIN\nFUNC G() {}\n"_s);
}

void TestFormat::rangesAsEachFormatterTakesThem()
{
    Setup setup;
    prepare(setup, m_bin.path());
    QTemporaryDir project;
    const auto argumentsFor{[&setup](Document &document) {
        TextDocument &text{*document.textDocument()};
        editLine(text, 0, text.buffer().line(0) + u" "_s);
        editLine(text, 2, text.buffer().line(2) + u" "_s);
        QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
        if (!setup.formatters.formatEdited(&document) || !formatted.wait()) {
            return QString{};
        }
        return text.text().trimmed();
    }};
    // gersemi: one argument, the ranges separated by commas.
    Document cmake;
    QVERIFY(open(cmake, project.filePath(u"CMakeLists.txt"_s), "set(a 1)\nset(b 2)\nset(c 3)\n", u"CMake"_s));
    QVERIFY(argumentsFor(cmake).contains(u"--line-ranges 1-1,3-3"_s));
    // ruff: one range, their span.
    Document python;
    QVERIFY(open(python, project.filePath(u"a.py"_s), "a = 1\nb = 2\nc = 3\n", u"Python"_s));
    QVERIFY(argumentsFor(python).contains(u"--range=1-3"_s));
}

void TestFormat::saveWaitsForFormatting()
{
    qputenv("KODE_TEST_FORMAT", "slow");
    Setup setup;
    prepare(setup, m_bin.path());
    QTemporaryDir project;
    Document document;
    QVERIFY(open(document, project.filePath(u"a.go"_s), "package main\n", u"Go"_s));
    QSignalSpy savable{&setup.formatters, &Formatters::savable};
    QVERIFY(setup.formatters.prepareSave(&document, Formatters::WholeDocument));
    QVERIFY(savable.wait(5000));
    QCOMPARE(savable.count(), 1);
    QCOMPARE(document.textDocument()->text(), u"PACKAGE MAIN\n"_s);
}

void TestFormat::saveStopsWaitingAfterTwoSeconds()
{
    qputenv("KODE_TEST_FORMAT", "hang");
    Setup setup;
    prepare(setup, m_bin.path());
    QTemporaryDir project;
    Document document;
    QVERIFY(open(document, project.filePath(u"a.go"_s), "package main\n", u"Go"_s));
    QSignalSpy savable{&setup.formatters, &Formatters::savable};
    QElapsedTimer clock;
    clock.start();
    QVERIFY(setup.formatters.prepareSave(&document, Formatters::WholeDocument));
    QVERIFY(savable.wait(5000));
    QVERIFY(clock.elapsed() >= 1900 && clock.elapsed() < 4000);
    // The formatter was stopped: nothing comes later.
    QTest::qWait(500);
    QCOMPARE(savable.count(), 1);
    QCOMPARE(document.textDocument()->text(), u"package main\n"_s);
}

void TestFormat::saveGoesOnWhenFormattingFails()
{
    qputenv("KODE_TEST_FORMAT", "fail");
    Setup setup;
    prepare(setup, m_bin.path());
    QTemporaryDir project;
    Document document;
    QVERIFY(open(document, project.filePath(u"a.go"_s), "package main\n", u"Go"_s));
    QSignalSpy savable{&setup.formatters, &Formatters::savable};
    QSignalSpy failed{&setup.formatters, &Formatters::formatFailed};
    QVERIFY(setup.formatters.prepareSave(&document, Formatters::WholeDocument));
    QVERIFY(savable.wait());
    QCOMPARE(failed.count(), 1);
}

void TestFormat::serverFormattingDroppedAfterAnEdit()
{
    Setup setup;
    QTemporaryDir folder;
    Document document;
    if (!onSlowServer(setup, folder, document, u"1"_s)) {
        QSKIP("python3 is not installed");
    }
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QVERIFY(setup.formatters.format(&document, 0, 0));
    // Edited before the answer: it was for another text.
    document.textDocument()->replace(0, 0, u"# a\n"_s, false, {});
    QVERIFY(formatted.wait(10000));
    QCOMPARE(document.textDocument()->text(), u"# a\nfrom alpine\n"_s);
    // Asked again, made.
    QVERIFY(setup.formatters.format(&document, 0, 0));
    QVERIFY(formatted.wait(10000));
    QCOMPARE(document.textDocument()->text(), u"# A\nfrom alpine\n"_s);
}

void TestFormat::saveDropsALateServerAnswer()
{
    Setup setup;
    QTemporaryDir folder;
    Document document;
    if (!onSlowServer(setup, folder, document, u"3"_s)) {
        QSKIP("python3 is not installed");
    }
    QSignalSpy savable{&setup.formatters, &Formatters::savable};
    QSignalSpy formatted{&setup.formatters, &Formatters::formatted};
    QVERIFY(setup.formatters.prepareSave(&document, Formatters::WholeDocument));
    QVERIFY(savable.wait(5000));
    // The answer after the 2 s: not made, the text saved stays.
    QTest::qWait(2000);
    QCOMPARE(document.textDocument()->text(), u"from alpine\n"_s);
    QVERIFY(!document.textDocument()->modified());
    QCOMPARE(formatted.count(), 0);
}

void TestFormat::nothingToFormatSavesNow()
{
    Setup setup;
    prepare(setup, m_bin.path());
    QTemporaryDir project;
    Document document;
    QVERIFY(open(document, project.filePath(u"a.go"_s), "package main\n", u"Go"_s));
    QVERIFY(!setup.formatters.prepareSave(&document, Formatters::Off));
    // Nothing edited.
    QVERIFY(!setup.formatters.prepareSave(&document, Formatters::EditedLines));
    Document plain;
    QVERIFY(open(plain, project.filePath(u"notes.txt"_s), "notes\n", QString{}));
    QVERIFY(!setup.formatters.prepareSave(&plain, Formatters::WholeDocument));
}

QTEST_MAIN(TestFormat)
