#include "tst_lint.h"

#include "Document.h"
#include "Fixes.h"
#include "Formatters.h"
#include "LanguageServers.h"
#include "LintOutput.h"
#include "Linters.h"
#include "TextDocument.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using kode::lint::Finding;
using kode::lint::Sources;

namespace
{

bool write(const QString &path, QByteArrayView bytes, bool executable = false)
{
    QDir{}.mkpath(QFileInfo{path}.path());
    QFile file{path};
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes.data(), bytes.size()) != bytes.size()) {
        return false;
    }
    file.close();
    return !executable || file.setPermissions(file.permissions() | QFileDevice::ExeOwner);
}

QByteArray read(const QString &path)
{
    QFile file{path};
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

// A stand-in ruff: for each file named, "x" at the start of its first line, fixed to "y".
constexpr QByteArrayView standInRuff{R"(#!/usr/bin/env python3
import json, sys
path = sys.argv[-1]
text = open(path, encoding="utf-8-sig").read()
findings = []
if text.startswith("x"):
    findings.append({"filename": path, "code": "X1", "message": "Say y", "url": "https://example.com/x1",
        "location": {"row": 1, "column": 1}, "end_location": {"row": 1, "column": 2},
        "fix": {"edits": [{"content": "y", "location": {"row": 1, "column": 1}, "end_location": {"row": 1, "column": 2}}]}})
print(json.dumps(findings))
)"};

// A stand-in clang-tidy: a finding in the header every source includes, fixed in the header and the source.
constexpr QByteArrayView standInClangTidy{R"(#!/usr/bin/env python3
import os, sys
fixes = [a.split("=", 1)[1] for a in sys.argv if a.startswith("--export-fixes=")][0]
source = sys.argv[-1]
header = os.path.join(os.path.dirname(source), "common.h")
with open(fixes, "w") as out:
    out.write(f"""---
MainSourceFile:  '{source}'
Diagnostics:
  - DiagnosticName:  demo-check
    DiagnosticMessage:
      Message:         'in the header'
      FilePath:        '{header}'
      FileOffset:      0
      Replacements:
        - FilePath:        '{header}'
          Offset:          0
          Length:          3
          ReplacementText: 'long'
    Level:           Warning
...
""")
)"};

} // namespace

void TestLint::readsClangTidysFixes()
{
    Sources sources;
    // "é" is two bytes: offsets after it are one more in bytes than in characters.
    sources.set(u"/p/a.cpp"_s, "// é\nint f(QString s);\n");
    sources.set(u"/p/a.h"_s, "int f(QString s);\n");
    const QByteArray yaml{R"(---
MainSourceFile:  '/p/a.cpp'
Diagnostics:
  - DiagnosticName:  performance-unnecessary-value-param
    DiagnosticMessage:
      Message:         'the parameter ''s'' is copied'
      FilePath:        '/p/a.cpp'
      FileOffset:      14
      Replacements:
        - FilePath:        '/p/a.cpp'
          Offset:          12
          Length:          0
          ReplacementText: 'const '
        - FilePath:        '/p/a.h'
          Offset:          6
          Length:          0
          ReplacementText: "const\t"
    Notes:
      - Message:         'a note elsewhere'
        FilePath:        '/usr/include/x.h'
        FileOffset:      3
        Replacements:    []
    Level:           Warning
    BuildDirectory:  '/p/build'
  - DiagnosticName:  bugprone-something
    DiagnosticMessage:
      Message:         plain message
      FilePath:        'a.cpp'
      FileOffset:      0
      Replacements:    []
    Level:           Error
    BuildDirectory:  '/p'
...
)"};
    const QList<Finding> findings{kode::lint::clangTidyFindings(yaml, sources)};
    QCOMPARE(findings.size(), 2);
    const Finding &first{findings.first()};
    QCOMPARE(first.code, u"performance-unnecessary-value-param"_s);
    QCOMPARE(first.message, u"the parameter 's' is copied"_s);
    QCOMPARE(first.source, u"clang-tidy"_s);
    QCOMPARE(first.start, 13);
    QCOMPARE(first.severity, Finding::Warning);
    QCOMPARE(first.fix.size(), 2);
    QCOMPARE(first.fix.at(0).start, 11);
    QCOMPARE(first.fix.at(0).text, u"const "_s);
    QCOMPARE(first.fix.at(1).file, u"/p/a.h"_s);
    QCOMPARE(first.fix.at(1).start, 6);
    QCOMPARE(first.fix.at(1).text, u"const\t"_s);
    QCOMPARE(findings.at(1).message, u"plain message"_s);
    // Relative to its BuildDirectory (a compilation database with relative paths).
    QCOMPARE(findings.at(1).file, u"/p/a.cpp"_s);
    QCOMPARE(findings.at(1).severity, Finding::Error);
    QVERIFY(findings.at(1).fix.isEmpty());
}

void TestLint::readsQmllint()
{
    Sources sources;
    sources.set(u"/p/Row.qml"_s, "Item {\n    width: foo\n}\n");
    const QByteArray json{
        R"({"files":[{"filename":"/p/Row.qml","success":false,"warnings":[{"charOffset":18,"column":12,"id":"unqualified","length":3,"line":2,"message":"Unqualified access","suggestions":[{"charOffset":18,"length":0,"replacement":"root.","message":"Qualify it"}],"type":"warning"},{"column":1,"id":"import","line":1,"message":"Not found","suggestions":[],"type":"critical"}]}],"revision":6})"
    };
    const QList<Finding> findings{kode::lint::qmllintFindings(json, sources)};
    QCOMPARE(findings.size(), 2);
    QCOMPARE(findings.first().code, u"unqualified"_s);
    QCOMPARE(findings.first().start, 18);
    QCOMPARE(findings.first().end, 21);
    QCOMPARE(findings.first().link, u"https://doc.qt.io/qt-6/qmllint-warnings-and-errors-unqualified.html"_s);
    QCOMPARE(findings.first().fix.size(), 1);
    QCOMPARE(findings.first().fix.first().text, u"root."_s);
    // No offset: placed by line and column.
    QCOMPARE(findings.at(1).start, 0);
    QCOMPARE(findings.at(1).severity, Finding::Error);
}

void TestLint::readsQmllintsDocumentEdits()
{
    Sources sources;
    sources.set(u"/p/Main.qml"_s, "import QtQuick\r\nItem {\r\n    onX: x\r\n}\r\n");
    // As qmllint 6.12 writes them: the edits under documentEdits, offsets counting the '\r's.
    const QByteArray json{R"({"files": [{"filename": "/p/Main.qml", "warnings": [
        {"id": "unqualified", "type": "warning", "message": "Unqualified access", "charOffset": 33, "length": 1,
         "suggestions": [
            {"documentEdits": [], "isAutoApplicable": false, "message": "no edit"},
            {"documentEdits": [{"filename": "Main.qml", "location": {"charOffset": 33, "length": 0},
                                "replacement": "root."}], "isAutoApplicable": true, "message": "qualify it"}]}
    ]}]})"};
    const QList<Finding> findings{kode::lint::qmllintFindings(json, sources)};
    QCOMPARE(findings.size(), 1);
    QCOMPARE(findings.first().start, 31);
    QCOMPARE(findings.first().fix.size(), 1);
    QCOMPARE(findings.first().fix.first().file, u"/p/Main.qml"_s);
    QCOMPARE(findings.first().fix.first().start, 31);
    QCOMPARE(findings.first().fix.first().count, 0);
    QCOMPARE(findings.first().fix.first().text, u"root."_s);
}

void TestLint::readsRuff()
{
    Sources sources;
    sources.set(u"/p/a.py"_s, "import os\nif x == None:\n    pass\n");
    const QByteArray json{
        R"([{"code":"E711","filename":"/p/a.py","message":"Comparison to `None`","url":"https://docs.astral.sh/ruff/rules/none-comparison",
        "location":{"row":2,"column":9},"end_location":{"row":2,"column":13},
        "fix":{"applicability":"unsafe","edits":[{"content":"x is None","location":{"row":2,"column":4},"end_location":{"row":2,"column":13}}]}},
        {"code":"F401","filename":"/p/a.py","message":"`os` imported but unused","url":"u","location":{"row":1,"column":8},"end_location":{"row":1,"column":10},
        "fix":{"edits":[{"content":"","location":{"row":1,"column":1},"end_location":{"row":2,"column":1}}]}}])"
    };
    QList<Finding> findings{kode::lint::ruffFindings(json, sources)};
    QCOMPARE(findings.size(), 2);
    QCOMPARE(findings.first().start, 18);
    QCOMPARE(findings.first().fix.first().start, 13);
    QCOMPARE(findings.first().fix.first().count, 9);
    // A whole line removed: up to the next line's start.
    QCOMPARE(findings.at(1).fix.first().start, 0);
    QCOMPARE(findings.at(1).fix.first().count, 10);
    kode::lint::describe(findings.first(), sources);
    QCOMPARE(findings.first().line, 1);
    QCOMPARE(findings.first().lineText, u"if x == None:"_s);
    QCOMPARE(findings.first().fixedLine, u"if x is None:"_s);
}

void TestLint::readsEslint()
{
    Sources sources;
    // CRLF: ESLint's ranges count the '\r's, the editor's text has none.
    sources.set(u"/p/a.js"_s, "var a = 1;\r\nvar b = 2\r\n");
    const QByteArray json{R"([{"filePath": "/p/a.js", "messages": [
        {"ruleId": "no-var", "severity": 2, "message": "Unexpected var.", "line": 2, "column": 1,
         "endLine": 2, "endColumn": 10, "fix": {"range": [12, 15], "text": "let"}},
        {"ruleId": "react/jsx-key", "severity": 1, "message": "Missing key.", "line": 1, "column": 5},
        {"ruleId": null, "severity": 1, "message": "File ignored because of a matching ignore pattern."},
        {"ruleId": null, "fatal": true, "severity": 2, "message": "Parsing error", "line": 1, "column": 1}
    ]}])"};
    const QList<Finding> findings{kode::lint::eslintFindings(json, sources)};
    QCOMPARE(findings.size(), 3);
    const Finding &noVar{findings.first()};
    QCOMPARE(noVar.source, u"eslint"_s);
    QCOMPARE(noVar.code, u"no-var"_s);
    QCOMPARE(noVar.link, u"https://eslint.org/docs/latest/rules/no-var"_s);
    QCOMPARE(noVar.severity, Finding::Error);
    QCOMPARE(noVar.start, 11);
    QCOMPARE(noVar.end, 20);
    QCOMPARE(noVar.fix.size(), 1);
    QCOMPARE(noVar.fix.first().start, 11);
    QCOMPARE(noVar.fix.first().count, 3);
    QCOMPARE(noVar.fix.first().text, u"let"_s);
    QVERIFY(findings.at(1).link.isEmpty());
    QCOMPARE(findings.at(1).severity, Finding::Warning);
    QCOMPARE(findings.at(2).message, u"Parsing error"_s);
}

void TestLint::prefersTheProjectsEslint()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    // On the search path: says nothing. The project's own: "var" fixed to "let".
    QVERIFY(write(bin.filePath(u"eslint"_s), "#!/bin/sh\necho '[]'\n", true));
    QVERIFY(write(
        project.filePath(u"node_modules/.bin/eslint"_s),
        R"(#!/usr/bin/env python3
import json, os, sys
path = os.path.realpath(sys.argv[-1])
print(json.dumps([{"filePath": path, "messages": [{"ruleId": "no-var", "severity": 2, "message": "Unexpected var.",
    "line": 1, "column": 1, "endLine": 1, "endColumn": 4, "fix": {"range": [0, 3], "text": "let"}}]}]))
)",
        true
    ));
    QVERIFY(write(project.filePath(u"a.js"_s), "var a = 1;\n"));

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    // node_modules is not linted, the project's eslint is the one run.
    QCOMPARE(linters.findings().size(), 1);
    QCOMPARE(linters.findings().first().code, u"no-var"_s);
    QCOMPARE(linters.apply({0}).made, 1);
    QCOMPARE(read(project.filePath(u"a.js"_s)), QByteArray{"let a = 1;\n"});
}

void TestLint::readsShellcheck()
{
    Sources sources;
    sources.set(u"/p/a.sh"_s, "#!/bin/sh\necho $1\n");
    const QByteArray json{
        R"({"comments":[{"file":"a.sh","line":2,"endLine":2,"column":6,"endColumn":8,"level":"info","code":2086,"message":"Double quote",
        "fix":{"replacements":[{"column":6,"endColumn":6,"endLine":2,"line":2,"replacement":"\""},{"column":8,"endColumn":8,"endLine":2,"line":2,"replacement":"\""}]}}]})"
    };
    QList<Finding> findings{kode::lint::shellcheckFindings(json, u"/p"_s, sources)};
    QCOMPARE(findings.size(), 1);
    QCOMPARE(findings.first().file, u"/p/a.sh"_s);
    QCOMPARE(findings.first().code, u"SC2086"_s);
    QCOMPARE(findings.first().link, u"https://www.shellcheck.net/wiki/SC2086"_s);
    QCOMPARE(findings.first().severity, Finding::Information);
    kode::lint::describe(findings.first(), sources);
    QCOMPARE(findings.first().fixedLine, u"echo \"$1\""_s);
}

void TestLint::readsCompilerLines()
{
    Sources sources;
    sources.set(u"/p/src/a.txt"_s, "one\ntwo three\n");
    const QByteArray output{"src/a.txt:2:5: warning: a word [rule-1]\n"
                            "src/a.txt:1: error: no column\n"
                            "src/a.txt:2:1: note: a note, skipped\n"
                            "not a finding\n"};
    const QList<Finding> findings{kode::lint::compilerFindings(output, u"/p"_s, u"mylint"_s, sources)};
    QCOMPARE(findings.size(), 2);
    QCOMPARE(findings.first().file, u"/p/src/a.txt"_s);
    QCOMPARE(findings.first().start, 8);
    QCOMPARE(findings.first().code, u"rule-1"_s);
    QCOMPARE(findings.first().message, u"a word"_s);
    QCOMPARE(findings.first().source, u"mylint"_s);
    QCOMPARE(findings.at(1).start, 0);
    QCOMPARE(findings.at(1).severity, Finding::Error);
}

void TestLint::linksClangTidyChecks()
{
    QCOMPARE(
        kode::lint::clangTidyLink(u"readability-braces-around-statements"_s),
        u"https://clang.llvm.org/extra/clang-tidy/checks/readability/braces-around-statements.html"_s
    );
    QCOMPARE(
        kode::lint::clangTidyLink(u"clang-analyzer-core.NullDereference"_s),
        u"https://clang.llvm.org/extra/clang-tidy/checks/clang-analyzer/core.NullDereference.html"_s
    );
    QVERIFY(kode::lint::clangTidyLink(u"clang-diagnostic-unused-variable"_s).isEmpty());
}

void TestLint::analyzesAProject()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"ruff"_s), standInRuff, true));
    QVERIFY(write(project.filePath(u"a.py"_s), "x = 1\n"));
    QVERIFY(write(project.filePath(u"pkg/b.py"_s), "x = 2\n"));
    QVERIFY(write(project.filePath(u"pkg/clean.py"_s), "z = 3\n"));
    // Left out: the build folder, git submodules, and files of no linter's language.
    QVERIFY(write(project.filePath(u".gitmodules"_s), "[submodule \"lib\"]\n\tpath = external/lib\n\turl = x\n"));
    QVERIFY(write(project.filePath(u"external/lib/c.py"_s), "x = 5\n"));
    QVERIFY(write(project.filePath(u"build/CMakeCache.txt"_s), ""));
    QVERIFY(write(project.filePath(u"build/gen.py"_s), "x = 4\n"));
    QVERIFY(write(project.filePath(u"notes.txt"_s), "x\n"));

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QVERIFY(linters.analyzing());
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.filesTotal(), 3);
    QCOMPARE(linters.filesDone(), 3);
    QCOMPARE(linters.findings().size(), 2);
    for (const Finding &finding : linters.findings()) {
        QCOMPARE(finding.code, u"X1"_s);
        QCOMPARE(finding.source, u"ruff"_s);
        QCOMPARE(finding.lineText, finding.file.endsWith(u"a.py"_s) ? u"x = 1"_s : u"x = 2"_s);
        QVERIFY(finding.fixedLine.startsWith(u"y = "_s));
    }
}

void TestLint::skipsEveryBuildFolder()
{
    // The database is Debug's (its generated sources listed); Release, newer, has none.
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"clang-tidy"_s), standInClangTidy, true));
    QVERIFY(write(project.filePath(u"common.h"_s), "int value;\n"));
    QVERIFY(write(project.filePath(u"a.cpp"_s), "#include \"common.h\"\n"));
    const QString root{QFileInfo{project.path()}.canonicalFilePath()};
    const QString debug{root + u"/build/debug"_s};
    QVERIFY(write(debug + u"/moc_a.cpp"_s, "int moc;\n"));
    QVERIFY(write(
        debug + u"/compile_commands.json"_s,
        u"[{\"directory\": \"%1\", \"file\": \"a.cpp\", \"command\": \"c++ a.cpp\"},"
        "{\"directory\": \"%2\", \"file\": \"moc_a.cpp\", \"command\": \"c++ moc_a.cpp\"}]"_s.arg(root, debug)
            .toUtf8()
    ));
    QVERIFY(write(debug + u"/CMakeCache.txt"_s, ""));
    QTest::qWait(1100);
    QVERIFY(write(root + u"/build/release/CMakeCache.txt"_s, ""));

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    QVERIFY(linters.analyze(QUrl::fromLocalFile(root)));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.filesTotal(), 1);
}

void TestLint::headerFindingCountsOnce()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"clang-tidy"_s), standInClangTidy, true));
    QVERIFY(write(project.filePath(u"common.h"_s), "int value;\n"));
    QVERIFY(write(project.filePath(u"a.cpp"_s), "#include \"common.h\"\n"));
    QVERIFY(write(project.filePath(u"b.cpp"_s), "#include \"common.h\"\n"));
    const QString root{project.path()};
    QVERIFY(write(
        project.filePath(u"build/compile_commands.json"_s),
        u"[{\"directory\": \"%1\", \"file\": \"a.cpp\", \"command\": \"c++ a.cpp\"},"
        "{\"directory\": \"%1\", \"file\": \"b.cpp\", \"command\": \"c++ b.cpp\"},"
        "{\"directory\": \"%1\", \"file\": \"a.cpp\", \"command\": \"c++ -DX a.cpp\"}]"_s.arg(root)
            .toUtf8()
    ));

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    QVERIFY(linters.analyze(QUrl::fromLocalFile(root)));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    // Each source once; the header's finding once.
    QCOMPARE(linters.filesTotal(), 2);
    QCOMPARE(linters.findings().size(), 1);
    QCOMPARE(linters.findings().first().file, QFileInfo{project.filePath(u"common.h"_s)}.canonicalFilePath());
    QCOMPARE(linters.findings().first().fixedLine, u"long value;"_s);
}

void TestLint::appliesAcrossFiles()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"ruff"_s), standInRuff, true));
    QVERIFY(write(project.filePath(u"a.py"_s), "x = 1\n"));
    QVERIFY(write(project.filePath(u"b.py"_s), "x = 2\n"));
    // a.py is open in the editor: edited there, one undo step; b.py on disk.
    kode::Document open;
    QVERIFY(open.load(QUrl::fromLocalFile(project.filePath(u"a.py"_s))));
    QTRY_VERIFY(!open.loading());

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    linters.setDocumentFinder([&open, &project](const QString &path) {
        return path == QFileInfo{project.filePath(u"a.py"_s)}.canonicalFilePath() ? &open : nullptr;
    });
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.findings().size(), 2);
    const kode::lint::Linters::Applied applied{linters.apply({0, 1})};
    QCOMPARE(applied.made, 2);
    QCOMPARE(applied.left, 0);
    QCOMPARE(open.textDocument()->text(), u"y = 1\n"_s);
    QVERIFY(open.textDocument()->modified());
    QCOMPARE(read(project.filePath(u"a.py"_s)), QByteArray{"x = 1\n"});
    QCOMPARE(read(project.filePath(u"b.py"_s)), QByteArray{"y = 2\n"});
    QVERIFY(linters.findings().isEmpty());
    QVERIFY(open.textDocument()->undo().has_value());
    QCOMPARE(open.textDocument()->text(), u"x = 1\n"_s);
}

void TestLint::readsLineEndsAndByteOrderMarks()
{
    Sources sources;
    sources.set(u"/p/a.cpp"_s, "\xEF\xBB\xBFint a;\r\nint b;\r\n");
    // As the editor shows it.
    QCOMPARE(sources.text(u"/p/a.cpp"_s), u"int a;\nint b;\n"_s);
    // Byte offsets past the mark; a line's end before its '\r'.
    QCOMPARE(sources.fromByte(u"/p/a.cpp"_s, 3), 0);
    QCOMPARE(sources.fromByte(u"/p/a.cpp"_s, 7), 4);
    QCOMPARE(sources.fromByte(u"/p/a.cpp"_s, 9), 6);
    QCOMPARE(sources.fromByte(u"/p/a.cpp"_s, 11), 7);
    QCOMPARE(sources.fromByte(u"/p/a.cpp"_s, 15), 11);
    QCOMPARE(sources.hashes().value(u"/p/a.cpp"_s), qHash(QByteArray{"int a;\nint b;\n"}));
    const kode::lint::SourceText source{kode::lint::sourceText("\xEF\xBB\xBFint a;\r\n")};
    QCOMPARE(kode::lint::sourceBytes(source.text, source), QByteArray{"\xEF\xBB\xBFint a;\r\n"});

    // Not UTF-8: decoded as Document does, offsets in its bytes.
    sources.set(u"/p/b.cpp"_s, "// caf\xE9\nint b;\n");
    QCOMPARE(sources.text(u"/p/b.cpp"_s), u"// café\nint b;\n"_s);
    QCOMPARE(sources.fromByte(u"/p/b.cpp"_s, 8), 8);
    QCOMPARE(sources.fromByte(u"/p/b.cpp"_s, 12), 12);
    const kode::lint::SourceText latin{kode::lint::sourceText("// caf\xE9\n")};
    QVERIFY(!latin.encoding.isEmpty());
    QCOMPARE(kode::lint::sourceBytes(u"// café!\n"_s, latin), QByteArray{"// caf\xE9!\n"});
    QVERIFY(!kode::lint::sourceBytes(u"// ☕\n"_s, latin).has_value());
}

void TestLint::fixesKeepLineEnds()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"ruff"_s), standInRuff, true));
    QVERIFY(write(project.filePath(u"a.py"_s), "x = 1\r\nz = 1\r\n"));
    QVERIFY(write(project.filePath(u"b.py"_s), "\xEF\xBB\xBFx = 2\r\nz = 2\r\n"));
    // a.py open: the editor's text has '\n' only.
    kode::Document open;
    QVERIFY(open.load(QUrl::fromLocalFile(project.filePath(u"a.py"_s))));
    QTRY_VERIFY(!open.loading());
    QCOMPARE(open.textDocument()->text(), u"x = 1\nz = 1\n"_s);

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    linters.setDocumentFinder([&open, &project](const QString &path) {
        return path == QFileInfo{project.filePath(u"a.py"_s)}.canonicalFilePath() ? &open : nullptr;
    });
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.findings().size(), 2);
    const kode::lint::Linters::Applied applied{linters.apply({0, 1})};
    QCOMPARE(applied.made, 2);
    QCOMPARE(applied.left, 0);
    QCOMPARE(open.textDocument()->text(), u"y = 1\nz = 1\n"_s);
    // On disk: its line ends and mark as they were.
    QCOMPARE(read(project.filePath(u"b.py"_s)), QByteArray{"\xEF\xBB\xBFy = 2\r\nz = 2\r\n"});
}

void TestLint::leavesAFileChangedSince()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"ruff"_s), standInRuff, true));
    QVERIFY(write(project.filePath(u"a.py"_s), "x = 1\n"));
    QVERIFY(write(project.filePath(u"b.py"_s), "x = 2\n"));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.findings().size(), 2);
    // Edited elsewhere since: its fix is left, the other made.
    QVERIFY(write(project.filePath(u"b.py"_s), "x = 22\n"));
    const kode::lint::Linters::Applied applied{linters.apply({0, 1})};
    QCOMPARE(applied.made, 1);
    QCOMPARE(applied.left, 1);
    QCOMPARE(read(project.filePath(u"a.py"_s)), QByteArray{"y = 1\n"});
    QCOMPARE(read(project.filePath(u"b.py"_s)), QByteArray{"x = 22\n"});
    QCOMPARE(linters.findings().size(), 1);
}

void TestLint::customLinterReplacesTheTable()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"ruff"_s), standInRuff, true));
    // Compiler-style lines: a finding per file.
    QVERIFY(write(bin.filePath(u"mylint"_s), "#!/bin/sh\necho \"$1:1:1: warning: mine [M1]\"\n", true));
    QVERIFY(write(project.filePath(u"a.py"_s), "x = 1\n"));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    linters.setCustomLinters({QVariantMap{{u"syntax"_s, u"Python"_s}, {u"command"_s, u"mylint {file}"_s}}});
    QCOMPARE(linters.custom().first().toMap().value(u"path"_s).toString(), bin.filePath(u"mylint"_s));
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.findings().size(), 1);
    QCOMPARE(linters.findings().first().code, u"M1"_s);
    QCOMPARE(linters.findings().first().source, u"mylint"_s);
}

void TestLint::aPluginLinterTakesAfterTheUsers()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"theirs"_s), "#!/bin/sh\necho \"$1:1:1: error: theirs [T1]\"\n", true));
    QVERIFY(write(bin.filePath(u"mylint"_s), "#!/bin/sh\necho \"$1:1:1: warning: mine [M1]\"\n", true));
    QVERIFY(write(project.filePath(u"a.py"_s), "x = 1\n"));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    linters.setPluginLinters({QVariantMap{{u"syntax"_s, u"Python"_s}, {u"command"_s, u"theirs {file}"_s}}});
    QCOMPARE(linters.pluginLinters().first().toMap().value(u"path"_s).toString(), bin.filePath(u"theirs"_s));
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.findings().size(), 1);
    QCOMPARE(linters.findings().first().code, u"T1"_s);
    // The user's own takes its place.
    linters.setCustomLinters({QVariantMap{{u"syntax"_s, u"Python"_s}, {u"command"_s, u"mylint {file}"_s}}});
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.findings().size(), 1);
    QCOMPARE(linters.findings().first().code, u"M1"_s);
}

void TestLint::analyzesWithRealLinters()
{
    const QStringList folders{
        u"/opt/homebrew/opt/llvm/bin"_s,
        u"/opt/homebrew/bin"_s,
        u"/usr/local/bin"_s,
        u"/opt/Qt/6.12.0/macos/bin"_s
    };
    QTemporaryDir project;
    const QString root{project.path()};
    QVERIFY(write(project.filePath(u".clang-tidy"_s), "Checks: \"-*,modernize-use-nullptr\"\n"));
    QVERIFY(write(project.filePath(u"a.cpp"_s), "int *f() { return 0; }\n"));
    QVERIFY(write(
        project.filePath(u"build/compile_commands.json"_s),
        u"[{\"directory\": \"%1\", \"file\": \"a.cpp\", \"arguments\": [\"c++\", \"-std=c++17\", \"-c\", \"a.cpp\"]}]"_s
            .arg(root)
            .toUtf8()
    ));
    QVERIFY(write(project.filePath(u"Main.qml"_s), "import QtQuick\nItem { width: missing }\n"));
    QVERIFY(write(project.filePath(u"a.py"_s), "import os\n"));
    QVERIFY(write(project.filePath(u"a.sh"_s), "#!/bin/sh\necho $1\n"));

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders(folders);
    kode::lint::Linters linters{servers};
    const auto found{[&linters](const QString &name) {
        return std::ranges::any_of(linters.tools(), [&name](const QVariant &tool) {
            return tool.toMap().value(u"name"_s) == name && !tool.toMap().value(u"path"_s).toString().isEmpty();
        });
    }};
    if (!found(u"clang-tidy"_s) && !found(u"qmllint"_s) && !found(u"ruff"_s) && !found(u"shellcheck"_s)) {
        QSKIP("no linter installed");
    }
    QVERIFY(linters.analyze(QUrl::fromLocalFile(root)));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 120000);
    const auto finding{[&linters](const QString &source) {
        const auto match{std::ranges::find_if(linters.findings(), [&source](const Finding &each) {
            return each.source == source;
        })};
        return match != linters.findings().cend() ? *match : Finding{};
    }};
    if (found(u"clang-tidy"_s)) {
        const Finding tidy{finding(u"clang-tidy"_s)};
        QCOMPARE(tidy.code, u"modernize-use-nullptr"_s);
        QCOMPARE(tidy.fixedLine, u"int *f() { return nullptr; }"_s);
    }
    if (found(u"qmllint"_s)) {
        QCOMPARE(finding(u"qmllint"_s).code, u"unqualified"_s);
    }
    if (found(u"ruff"_s)) {
        QCOMPARE(finding(u"ruff"_s).code, u"F401"_s);
        QVERIFY(!finding(u"ruff"_s).fix.isEmpty());
    }
    if (found(u"shellcheck"_s)) {
        QCOMPARE(finding(u"shellcheck"_s).fixedLine, u"echo \"$1\""_s);
    }
    QVERIFY2(linters.notes().isEmpty(), qPrintable(linters.notes().join(u'\n')));
}

void TestLint::formatsClangTidysFixes()
{
    const QString llvm{u"/opt/homebrew/opt/llvm/bin"_s};
    if (!QFileInfo::exists(llvm + u"/clang-tidy"_s) || !QFileInfo::exists(llvm + u"/clang-format"_s)) {
        QSKIP("no clang-tidy and clang-format");
    }
    QTemporaryDir project;
    const QString root{project.path()};
    QVERIFY(write(project.filePath(u".clang-tidy"_s), "Checks: \"-*,misc-const-correctness\"\n"));
    QVERIFY(write(project.filePath(u".clang-format"_s), "BasedOnStyle: LLVM\nIndentWidth: 4\n"));
    QVERIFY(write(
        project.filePath(u"a.cpp"_s),
        "struct S {};\nS *g();\nvoid f()\n{\n    S *const p{g()};\n    (void)p;\n}\n"
    ));
    QVERIFY(write(
        project.filePath(u"build/compile_commands.json"_s),
        u"[{\"directory\": \"%1\", \"file\": \"a.cpp\", \"arguments\": [\"c++\", \"-std=c++17\", \"-c\", \"a.cpp\"]}]"_s
            .arg(root)
            .toUtf8()
    ));
    kode::Document open;
    QVERIFY(open.load(QUrl::fromLocalFile(project.filePath(u"a.cpp"_s))));
    QTRY_VERIFY(!open.loading());
    open.textDocument()->setSyntax(u"C++"_s);

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({llvm});
    kode::format::Formatters formatters{servers};
    kode::lint::Linters linters{servers};
    linters.setDocumentFinder([&open, &project](const QString &path) {
        return path == QFileInfo{project.filePath(u"a.cpp"_s)}.canonicalFilePath() ? &open : nullptr;
    });
    QObject::connect(
        &linters,
        &kode::lint::Linters::fixedInDocument,
        &formatters,
        [&formatters](auto *document, const auto &lines) { formatters.formatFixed(*document, lines); }
    );
    QSignalSpy formatted{&formatters, &kode::format::Formatters::formatted};
    QVERIFY(linters.analyze(QUrl::fromLocalFile(root)));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 60000);
    QCOMPARE(linters.findings().size(), 1);
    QCOMPARE(linters.apply({0}).made, 1);
    // clang-tidy's text is " const" before the '*': formatted, as clang-tidy -fix does.
    QTRY_COMPARE_WITH_TIMEOUT(formatted.count(), 1, 30000);
    QCOMPARE(
        open.textDocument()->text(),
        u"struct S {};\nS *g();\nvoid f()\n{\n    S const *const p{g()};\n    (void)p;\n}\n"_s
    );

    // Without the project's .clang-format: left as clang-tidy wrote it.
    QVERIFY(QFile::remove(project.filePath(u".clang-format"_s)));
    QVERIFY(!formatters.formatFixed(open, {{.first = 4, .last = 4}}));
}

void TestLint::readsQmllintResponseFiles()
{
    const kode::lint::QmllintModule module{kode::lint::qmllintModule(
        "--bare\n-I\n/b/qml\n--resource\n/b/a.qrc\n/p/Main.qml\n/p/Row.qml\n--json\n/b/out.json\n"
    )};
    QCOMPARE(module.files, (QStringList{u"/p/Main.qml"_s, u"/p/Row.qml"_s}));
    QCOMPARE(module.options, (QStringList{u"--bare"_s, u"-I"_s, u"/b/qml"_s, u"--resource"_s, u"/b/a.qrc"_s}));
}

void TestLint::lintsQmlAsItsBuildDoes()
{
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({u"/opt/Qt/6.12.0/macos/bin"_s});
    kode::lint::Linters linters{servers};
    const bool found{std::ranges::any_of(linters.tools(), [](const QVariant &tool) {
        return tool.toMap().value(u"name"_s) == u"qmllint"_s && !tool.toMap().value(u"path"_s).toString().isEmpty();
    })};
    if (!found) {
        QSKIP("qmllint not installed");
    }
    QTemporaryDir project;
    const QString root{QFileInfo{project.path()}.canonicalFilePath()};
    // A module only the build's options point to.
    QVERIFY(write(project.filePath(u"modules/Shapes/qmldir"_s), "module Shapes\nBox 1.0 Box.qml\n"));
    QVERIFY(write(project.filePath(u"modules/Shapes/Box.qml"_s), "import QtQuick\nRectangle {}\n"));
    QVERIFY(write(project.filePath(u"Main.qml"_s), "import QtQuick\nimport Shapes\nItem { Box {} }\n"));
    QVERIFY(write(project.filePath(u"build/CMakeCache.txt"_s), ""));
    QVERIFY(
        write(project.filePath(u"build/.rcc/qmllint/app.rsp"_s), u"-I\n%1/modules\n%1/Main.qml\n"_s.arg(root).toUtf8())
    );
    QVERIFY(linters.analyze(QUrl::fromLocalFile(root)));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 60000);
    const auto imports{std::ranges::count_if(linters.findings(), [](const Finding &finding) {
        return finding.code == u"import"_s;
    })};
    QCOMPARE(imports, 0);
}

void TestLint::lintsAHeaderAlone()
{
    // Not in the compilation database: clang-tidy infers its flags from a source like it.
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"clang-tidy"_s), standInClangTidy, true));
    QVERIFY(QDir{project.path()}.mkdir(u".git"_s));
    QVERIFY(write(project.filePath(u"common.h"_s), "int value;\n"));
    QVERIFY(write(project.filePath(u"a.cpp"_s), "int a;\n"));
    QVERIFY(write(project.filePath(u"notes.txt"_s), "int value;\n"));
    const QString root{QFileInfo{project.path()}.canonicalFilePath()};
    QVERIFY(write(
        project.filePath(u"build/compile_commands.json"_s),
        u"[{\"directory\": \"%1\", \"file\": \"a.cpp\", \"command\": \"c++ a.cpp\"}]"_s.arg(root).toUtf8()
    ));
    const QString header{root + u"/common.h"_s};

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    linters.setLintFiles(true);
    QSignalSpy linted{&linters, &kode::lint::Linters::filesLinted};
    linters.lintFile(root + u"/notes.txt"_s);
    linters.lintFile(header);
    QTRY_COMPARE_WITH_TIMEOUT(linted.count(), 1, 30000);
    QCOMPARE(linted.first().first().toStringList(), QStringList{header});
    QCOMPARE(linters.findings().size(), 1);
    QCOMPARE(linters.findings().first().file, header);
}

void TestLint::lintsAFileAlone()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"ruff"_s), standInRuff, true));
    QVERIFY(QDir{project.path()}.mkdir(u".git"_s));
    QVERIFY(write(project.filePath(u"a.py"_s), "x = 1\n"));
    QVERIFY(write(project.filePath(u"b.py"_s), "x = 2\n"));
    const QString file{QFileInfo{project.filePath(u"a.py"_s)}.canonicalFilePath()};

    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    QSignalSpy linted{&linters, &kode::lint::Linters::filesLinted};
    // Off: nothing runs.
    linters.lintFile(file);
    QTest::qWait(100);
    QCOMPARE(linted.count(), 0);

    linters.setLintFiles(true);
    linters.lintFile(file);
    QTRY_COMPARE_WITH_TIMEOUT(linted.count(), 1, 30000);
    QCOMPARE(linted.first().first().toStringList(), QStringList{file});
    // Only that file: not the project.
    QCOMPARE(linters.findings().size(), 1);
    QVERIFY(!linters.analyzing());

    kode::TextDocument text;
    text.setText(u"x = 1\n"_s);
    const auto diagnostics{linters.diagnosticsFor(file, text)};
    QVERIFY(diagnostics.has_value());
    QCOMPARE(diagnostics->size(), 1);
    QCOMPARE(diagnostics->first().code, u"X1"_s);
    QCOMPARE(diagnostics->first().source, u"ruff"_s);
    QCOMPARE(diagnostics->first().fixes.size(), 1);
    QCOMPARE(diagnostics->first().fixes.first().changes.first().text, u"y"_s);
    // Another text of it: its findings are not this one's.
    text.setText(u"\nx = 1\n"_s);
    QVERIFY(!linters.diagnosticsFor(file, text).has_value());
    // A file never linted has none.
    QVERIFY(linters.diagnosticsFor(project.filePath(u"b.py"_s), text)->isEmpty());

    // Linted again once fixed: its finding is gone.
    QVERIFY(write(project.filePath(u"a.py"_s), "y = 1\n"));
    linters.lintFile(file);
    QTRY_COMPARE_WITH_TIMEOUT(linted.count(), 2, 30000);
    QVERIFY(linters.findings().isEmpty());
    text.setText(u"y = 1\n"_s);
    QVERIFY(linters.diagnosticsFor(file, text)->isEmpty());
}

void TestLint::projectsKeepTheirFindings()
{
    QTemporaryDir bin;
    QTemporaryDir first;
    QTemporaryDir second;
    QVERIFY(write(bin.filePath(u"ruff"_s), standInRuff, true));
    QVERIFY(write(first.filePath(u"a.py"_s), "x = 1\n"));
    QVERIFY(write(second.filePath(u"b.py"_s), "x = 2\n"));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    QVERIFY(linters.analyze(QUrl::fromLocalFile(first.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QVERIFY(linters.analyze(QUrl::fromLocalFile(second.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.findings().size(), 2);

    kode::lsp::Fixes fixes;
    fixes.setLinters(&linters);
    fixes.setProject(true);
    fixes.setFolder(QUrl::fromLocalFile(first.path()));
    fixes.setActive(true);
    fixes.setAllCollapsed(false);
    // Its check and its one finding.
    QCOMPARE(fixes.rowCount(), 2);
    QCOMPARE(fixes.data(fixes.index(1), kode::lsp::Fixes::FileRole).toString(), u"a.py"_s);
    fixes.setFolder(QUrl::fromLocalFile(second.path()));
    QCOMPARE(fixes.data(fixes.index(1), kode::lsp::Fixes::FileRole).toString(), u"b.py"_s);
    // Analyzed again: its own replaced, the other's kept.
    QVERIFY(linters.analyze(QUrl::fromLocalFile(first.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    QCOMPARE(linters.findings().size(), 2);
}

void TestLint::analysisOutlivesTheSheet()
{
    QTemporaryDir bin;
    QTemporaryDir project;
    QVERIFY(write(bin.filePath(u"ruff"_s), standInRuff, true));
    QVERIFY(write(project.filePath(u"a.py"_s), "x = 1\n"));
    QVERIFY(write(project.filePath(u"b.py"_s), "x = 2\n"));
    kode::lsp::LanguageServers servers;
    servers.setSearchFolders({bin.path()});
    kode::lint::Linters linters{servers};
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);

    kode::lsp::Fixes fixes;
    fixes.setLinters(&linters);
    fixes.setProject(true);
    fixes.setFolder(QUrl::fromLocalFile(project.path()));
    fixes.setActive(true);
    fixes.setAllCollapsed(false);
    QCOMPARE(fixes.rowCount(), 3);
    QCOMPARE(fixes.selectedCount(), 2);
    // One left out, the sheet closed (a finding shown) and opened again: as it was.
    fixes.toggle(2);
    QCOMPARE(fixes.selectedCount(), 1);
    fixes.setActive(false);
    fixes.setActive(true);
    QCOMPARE(fixes.rowCount(), 3);
    QCOMPARE(fixes.selectedCount(), 1);

    // Analyzed again while hidden: the new findings shown.
    fixes.setActive(false);
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 30000);
    fixes.setActive(true);
    QCOMPARE(fixes.selectedCount(), 2);

    // Cleared: nothing kept.
    linters.clear();
    QVERIFY(linters.findings().isEmpty());
    QVERIFY(linters.folder().isEmpty());
    QCOMPARE(linters.filesDone(), 0);
    QCOMPARE(fixes.rowCount(), 0);
}

QTEST_MAIN(TestLint)
