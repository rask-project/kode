#include "tst_document.h"

#include "Comparison.h"
#include "Document.h"
#include "EditorView.h"
#include "Merge.h"
#include "TextCodec.h"

#include <QBuffer>
#include <QFile>
#include <QSignalSpy>
#include <QTest>

namespace
{

void writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

constexpr qsizetype largeSize{qsizetype{3} * 1024 * 1024};

QByteArray readFile(const QString &path)
{
    QFile file{path};
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

} // namespace

void TestDocument::initTestCase()
{
    QVERIFY(m_dir.isValid());
}

QString TestDocument::path(const QString &name) const
{
    return m_dir.filePath(name);
}

void TestDocument::roundTripsUtf8()
{
    const QByteArray bytes{"olá, mundo — ℝ ☃ 日本語\n"};
    writeFile(path(QStringLiteral("utf8.txt")), bytes);
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("utf8.txt")))));
    QCOMPARE(editor.text(), QString::fromUtf8(bytes));
    QVERIFY(document.saveAs(QUrl::fromLocalFile(path(QStringLiteral("utf8-copy.txt")))));
    QCOMPARE(readFile(path(QStringLiteral("utf8-copy.txt"))), bytes);
}

void TestDocument::keepsCrlf()
{
    const QByteArray bytes{"one\r\ntwo\r\n\r\nthree"};
    writeFile(path(QStringLiteral("crlf.txt")), bytes);
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("crlf.txt")))));
    // The editor sees plain newlines.
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo\n\nthree"));
    QVERIFY(document.saveAs(QUrl::fromLocalFile(path(QStringLiteral("crlf-copy.txt")))));
    QCOMPARE(readFile(path(QStringLiteral("crlf-copy.txt"))), bytes);
}

void TestDocument::keepsLfAndFinalNewline()
{
    const QByteArray bytes{"a\nb\n"};
    writeFile(path(QStringLiteral("lf.txt")), bytes);
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("lf.txt")))));
    QVERIFY(document.save());
    QCOMPARE(readFile(path(QStringLiteral("lf.txt"))), bytes);
}

void TestDocument::keepsNonBreakingSpaces()
{
    const QByteArray bytes{"a\xc2\xa0"
                           "b\n"};
    writeFile(path(QStringLiteral("nbsp.txt")), bytes);
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("nbsp.txt")))));
    QVERIFY(document.save());
    QCOMPARE(readFile(path(QStringLiteral("nbsp.txt"))), bytes);
}

void TestDocument::reportsMissingFile()
{
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    const QSignalSpy errors{&document, &kode::Document::errorOccurred};
    QVERIFY(!document.load(QUrl::fromLocalFile(path(QStringLiteral("missing.txt")))));
    QCOMPARE(errors.count(), 1);
    QVERIFY(document.fileUrl().isEmpty());
}

void TestDocument::readsWindows1252WhenNotUtf8()
{
    const QByteArray bytes{"caf\xe9 \x80\n"};
    writeFile(path(QStringLiteral("cp1252.txt")), bytes);
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("cp1252.txt")))));
    QCOMPARE(document.encoding(), QStringLiteral("Windows-1252"));
    QCOMPARE(editor.text(), QStringLiteral("café €\n"));
    QVERIFY(document.save());
    QCOMPARE(readFile(path(QStringLiteral("cp1252.txt"))), bytes);
}

void TestDocument::readsUtf8CutAcrossBlocks()
{
    // Characters of 2, 3 and 4 bytes across every block boundary (4 MB).
    const QString characters{QStringLiteral("é€😀")};
    QString expected;
    for (qsizetype padding{0}; expected.size() < qsizetype{9} * 1024 * 1024; ++padding) {
        expected += QString{padding % 7, QLatin1Char('a')} + characters;
    }
    QByteArray bytes{expected.toUtf8()};
    QBuffer device{&bytes};
    QVERIFY(device.open(QIODevice::ReadOnly));
    const std::expected<kode::codec::Decoded, QString> decoded{kode::codec::readFile(device)};
    QVERIFY(decoded.has_value());
    QCOMPARE(decoded->format.encoding, QStringLiteral("UTF-8"));
    QVERIFY(decoded->text == expected);
}

void TestDocument::readsAFileEndingInACutCharacter()
{
    // "é" without its second byte: not UTF-8, so Windows-1252.
    QByteArray bytes{QByteArrayLiteral("caf\xc3")};
    QBuffer device{&bytes};
    QVERIFY(device.open(QIODevice::ReadOnly));
    const std::expected<kode::codec::Decoded, QString> decoded{kode::codec::readFile(device)};
    QVERIFY(decoded.has_value());
    QCOMPARE(decoded->format.encoding, QStringLiteral("Windows-1252"));
    QCOMPARE(decoded->text, QStringLiteral("caf\u00c3"));
}

void TestDocument::keepsTheByteOrderMark()
{
    const QByteArray bytes{"\xEF\xBB\xBF"
                           "bom\n"};
    writeFile(path(QStringLiteral("bom.txt")), bytes);
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("bom.txt")))));
    QVERIFY(document.byteOrderMark());
    QCOMPARE(editor.text(), QStringLiteral("bom\n"));
    QVERIFY(document.save());
    QCOMPARE(readFile(path(QStringLiteral("bom.txt"))), bytes);
}

void TestDocument::reopensWithAnotherEncoding()
{
    writeFile(path(QStringLiteral("utf8-as-latin1.txt")), QByteArray{"caf\xC3\xA9"});
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("utf8-as-latin1.txt")))));
    QCOMPARE(editor.text(), QStringLiteral("café"));
    QVERIFY(document.reopen(QStringLiteral("ISO-8859-1")));
    QCOMPARE(document.encoding(), QStringLiteral("ISO-8859-1"));
    QCOMPARE(editor.text(), QStringLiteral("cafÃ©"));
}

void TestDocument::convertsEncodingAndLineEnding()
{
    writeFile(path(QStringLiteral("convert.txt")), QByteArray{"a\xC3\xA9\nb\n"});
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("convert.txt")))));
    document.setEncoding(QStringLiteral("UTF-16LE"));
    document.setCrlf(true);
    QVERIFY(document.modified());
    QVERIFY(document.save());
    QVERIFY(!document.modified());
    QCOMPARE(readFile(path(QStringLiteral("convert.txt"))), QByteArray("a\0\xE9\0\r\0\n\0b\0\r\0\n\0", 14));
}

void TestDocument::refusesCharactersTheEncodingLacks()
{
    writeFile(path(QStringLiteral("lacks.txt")), QByteArray{"\xE2\x82\xAC\n"});
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("lacks.txt")))));
    document.setEncoding(QStringLiteral("ISO-8859-1"));
    const QSignalSpy errors{&document, &kode::Document::errorOccurred};
    QVERIFY(!document.save());
    QCOMPARE(errors.count(), 1);
    QCOMPARE(readFile(path(QStringLiteral("lacks.txt"))), QByteArray{"\xE2\x82\xAC\n"});
}

void TestDocument::tracksModified()
{
    writeFile(path(QStringLiteral("edit.txt")), QByteArray{"text\n"});
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("edit.txt")))));
    QVERIFY(!document.modified());

    const QSignalSpy modifiedSpy{&document, &kode::Document::modifiedChanged};
    editor.setCursorPosition(editor.length());
    editor.insert(QStringLiteral("more\n"));
    QVERIFY(document.modified());
    QVERIFY(!modifiedSpy.isEmpty());

    QVERIFY(document.save());
    QVERIFY(!document.modified());
    QCOMPARE(readFile(path(QStringLiteral("edit.txt"))), QByteArray{"text\nmore\n"});
}

void TestDocument::clearsToUntitled()
{
    writeFile(path(QStringLiteral("clear.txt")), QByteArray{"text\n"});
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("clear.txt")))));
    document.clear();
    QVERIFY(document.fileUrl().isEmpty());
    QCOMPARE(document.fileName(), QStringLiteral("Untitled"));
    QVERIFY(editor.text().isEmpty());
    const QSignalSpy errors{&document, &kode::Document::errorOccurred};
    QVERIFY(!document.save());
    QCOMPARE(errors.count(), 1);
}

void TestDocument::startsAFileNotWrittenYet()
{
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    const QUrl file{QUrl::fromLocalFile(path(QStringLiteral("new/folders/notes.md")))};
    document.startFile(file);
    QCOMPARE(document.fileUrl(), file);
    QVERIFY(!document.modified());
    QCOMPARE(document.textDocument()->syntax(), QStringLiteral("Markdown"));
    editor.insert(QStringLiteral("# Notes\n"));
    QVERIFY(document.save());
    QCOMPARE(readFile(file.toLocalFile()), QByteArray{"# Notes\n"});
}

void TestDocument::reloadsAChangeOnDisk()
{
    const QString file{path(QStringLiteral("watched.txt"))};
    writeFile(file, QByteArray{"first\nsecond\n"});
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(file)));
    editor.setCursorPosition(6);
    writeFile(file, QByteArray{"first\nchanged elsewhere\n"});
    QVERIFY(QTest::qWaitFor([&editor] { return editor.text().contains(QStringLiteral("elsewhere")); }));
    QVERIFY(!document.modified());
    QCOMPARE(editor.cursorPosition(), 6);
}

void TestDocument::reportsAChangeOnDiskWhenModified()
{
    const QString file{path(QStringLiteral("conflict.txt"))};
    writeFile(file, QByteArray{"mine\n"});
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(file)));
    editor.insert(QStringLiteral("typed "));
    QSignalSpy changed{&document, &kode::Document::changedOnDisk};
    writeFile(file, QByteArray{"theirs, longer\n"});
    QVERIFY(changed.wait());
    QCOMPARE(editor.text(), QStringLiteral("typed mine\n"));
    QVERIFY(document.reload());
    QCOMPARE(editor.text(), QStringLiteral("theirs, longer\n"));
}

void TestDocument::ignoresItsOwnSaves()
{
    const QString file{path(QStringLiteral("own.txt"))};
    writeFile(file, QByteArray{"text\n"});
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QVERIFY(document.load(QUrl::fromLocalFile(file)));
    editor.insert(QStringLiteral("more "));
    QSignalSpy changed{&document, &kode::Document::changedOnDisk};
    QVERIFY(document.save());
    editor.insert(QStringLiteral("again "));
    QVERIFY(!changed.wait(500));
    QCOMPARE(editor.text(), QStringLiteral("more again text\n"));
}

void TestDocument::readsALargeFileOffTheGuiThread()
{
    const QUrl url{writeLargeFile(QStringLiteral("large.cpp"))};
    kode::EditorView editor;
    kode::Document document;
    editor.setDocument(document.textDocument());
    QSignalSpy loaded{&document, &kode::Document::loadingChanged};
    // Who waits for the loading finds the text in by then.
    qsizetype linesWhenLoaded{0};
    connect(&document, &kode::Document::loadingChanged, &document, [&] {
        linesWhenLoaded = document.textDocument()->buffer().lineCount();
    });
    QVERIFY(document.load(url));
    QVERIFY(document.loading());
    QVERIFY(loaded.wait());
    QVERIFY(linesWhenLoaded > 1);
    QVERIFY(!document.loading());
    QVERIFY(document.crlf());
    QVERIFY(editor.text().startsWith(QStringLiteral("int value = 42; // the answer\nint")));
}

void TestDocument::namesALargeFileWhileReadingIt()
{
    kode::Document document;
    QVERIFY(document.load(writeLargeFile(QStringLiteral("named.cpp"))));
    QCOMPARE(document.fileName(), QStringLiteral("named.cpp"));
    QVERIFY(!document.modified());
}

void TestDocument::refusesToSaveWhileReading()
{
    kode::Document document;
    const QSignalSpy errors{&document, &kode::Document::errorOccurred};
    QVERIFY(document.load(writeLargeFile(QStringLiteral("unsaved.cpp"))));
    // Its text is not there yet: saving would empty the file.
    QVERIFY(!document.save());
    QCOMPARE(errors.size(), 1);
}

void TestDocument::reportsALargeFileItCannotRead()
{
    // Bytes that are not UTF-8 (read as Windows-1252), then asked for as UTF-8.
    writeFile(path(QStringLiteral("odd.txt")), QByteArray(largeSize, '\xE9'));
    kode::Document document;
    QSignalSpy failed{&document, &kode::Document::loadFailed};
    QVERIFY(document.load(QUrl::fromLocalFile(path(QStringLiteral("odd.txt")))));
    // A reopen replaces the first read: only its result counts.
    QVERIFY(document.reopen(QStringLiteral("UTF-8")));
    QVERIFY(failed.wait());
}

QUrl TestDocument::writeLargeFile(const QString &name) const
{
    // Past the size read on a worker thread, with CRLF line endings.
    const QByteArray line{"int value = 42; // the answer\r\n"};
    writeFile(path(name), line.repeated(largeSize / line.size()));
    return QUrl::fromLocalFile(path(name));
}

void TestDocument::alignsAComparison()
{
    using namespace Qt::StringLiterals;
    // A line changed, one added after it, one removed further down.
    const kode::Comparison::Sides sides{kode::Comparison::align(u"a\nb\nc\nd\ne\n"_s, u"a\nB\nx\nc\ne\n"_s)};
    QCOMPARE(sides.before, u"a\nb\n\nc\nd\ne"_s);
    QCOMPARE(sides.after, u"a\nB\nx\nc\n\ne"_s);
    // Each side's own numbers; 0 where it has no line.
    QCOMPARE(sides.beforeNumbers, (QList<qint32>{1, 2, 0, 3, 4, 5}));
    QCOMPARE(sides.afterNumbers, (QList<qint32>{1, 2, 3, 4, 0, 5}));
    QCOMPARE(sides.changes, (QList<qint32>{1, 4}));
    QCOMPARE(sides.beforeBands.size(), 3);
    QCOMPARE(sides.beforeBands.at(0).first, 1);
    QCOMPARE(sides.beforeBands.at(0).count, 1);
    QCOMPARE(sides.beforeBands.at(1).first, 2);
    QCOMPARE(sides.beforeBands.at(2).first, 4);
    QCOMPARE(sides.afterBands.size(), 2);
    QCOMPARE(sides.afterBands.at(0).count, 2);
    QCOMPARE(sides.afterBands.at(1).first, 4);

    // A new file: all added, the left blank.
    const kode::Comparison::Sides added{kode::Comparison::align({}, u"x\ny\n"_s)};
    QCOMPARE(added.before, u"\n"_s);
    QCOMPARE(added.afterNumbers, (QList<qint32>{1, 2}));
    QCOMPARE(added.beforeNumbers, (QList<qint32>{0, 0}));

    kode::Comparison comparison;
    QSignalSpy changed{&comparison, &kode::Comparison::changed};
    comparison.setTexts(u"x.cpp"_s, u"a\nb\nc\nd\ne\n"_s, u"a\nB\nx\nc\ne\n"_s, {u"HEAD"_s, u"Index"_s});
    QTRY_VERIFY(comparison.ready());
    QCOMPARE(comparison.before()->lineNumberText(2), QString{});
    QCOMPARE(comparison.before()->lineNumberText(3), u"3"_s);
    QCOMPARE(comparison.before()->syntax(), u"C++"_s);
    QCOMPARE(comparison.changeFrom(0, true), 1);
    QCOMPARE(comparison.changeFrom(1, true), 4);
    QCOMPARE(comparison.changeFrom(4, true), 1);
    QCOMPARE(comparison.changeFrom(1, false), 4);
    QCOMPARE(comparison.changeFrom(5, false), 4);
}

void TestDocument::unifiesAComparison()
{
    using namespace Qt::StringLiterals;
    const kode::Comparison::Sides one{kode::Comparison::align(u"a\nold b\nc\nd\n"_s, u"a\nnew b\nc\nadded\nd\n"_s, true)
    };
    QCOMPARE(one.after, u"a\nold b\nnew b\nc\nadded\nd"_s);
    // The after side's numbers; removed lines none.
    QCOMPARE(one.afterNumbers, (QList<qint32>{1, 0, 2, 3, 4, 5}));
    QCOMPARE(one.changes, (QList<qint32>{1, 4}));
    QCOMPARE(one.afterBands.size(), 3);
    QCOMPARE(one.afterSpans.size(), 2);
    QCOMPARE(one.afterSpans.at(0).line, 1);
    QCOMPARE(one.afterSpans.at(1).line, 2);
    QVERIFY(one.before.isEmpty());
}

void TestDocument::reviewsAComparison()
{
    using namespace Qt::StringLiterals;
    const QString before{u"a\nb\nc\nd\ne\n"_s};
    const QString after{u"a\nB\nc\nd\nx\ne\n"_s};
    kode::Comparison comparison;
    QSignalSpy completed{&comparison, &kode::Comparison::reviewCompleted};
    const QSignalSpy shown{&comparison, &kode::Comparison::textsShown};
    comparison.review(QUrl{u"file:///x.txt"_s}, before, after, {u"Now"_s, u"Agent"_s});
    QTRY_VERIFY(comparison.ready());
    QCOMPARE(shown.size(), 1);
    QVERIFY(comparison.reviewing());
    QCOMPARE(comparison.changeCount(), 2);
    QCOMPARE(comparison.undecided(), 2);
    // Each side's actions above each change: lines still face lines.
    QCOMPARE(comparison.before()->decorations().actionLines(), (QList<qsizetype>{1, 4}));
    QCOMPARE(comparison.after()->decorations().actionLines(), (QList<qsizetype>{1, 4}));

    comparison.decide(0, kode::Comparison::Accepted);
    emit comparison.after()->actionActivated(4, u"reject:1"_s);
    QCOMPARE(comparison.undecided(), 0);
    comparison.complete();
    QCOMPARE(completed.size(), 1);
    QCOMPARE(completed.at(0).at(1).toString(), u"a\nB\nc\nd\ne\n"_s);
    const auto rejected{completed.at(0).at(2).value<QList<kode::format::LineChange>>()};
    QCOMPARE(rejected.size(), 1);
    QCOMPARE(rejected.at(0).after, 4);
    QCOMPARE(rejected.at(0).afterCount, 1);

    // Undone, then all rejected: the text as it was; the decisions kept through Inline.
    emit comparison.before()->actionActivated(1, u"undo:0"_s);
    QCOMPARE(comparison.undecided(), 1);
    comparison.decideAll(kode::Comparison::Rejected);
    comparison.setUnified(true);
    QTRY_VERIFY(comparison.ready());
    QCOMPARE(comparison.undecided(), 0);
    // Inline is not new texts: the view stays where it is.
    QCOMPARE(shown.size(), 1);
    comparison.complete();
    QCOMPARE(completed.at(1).at(1).toString(), before);

    // Without a final line break, and a file made from nothing.
    const QList<kode::format::LineChange> changes{kode::format::lineDiff(u"a\nb"_s, u"a\nc"_s)};
    QCOMPARE(kode::Comparison::reviewed(u"a\nb"_s, u"a\nc"_s, changes, {true}), u"a\nc"_s);
    QCOMPARE(kode::Comparison::reviewed(u"a\nb"_s, u"a\nc"_s, changes, {false}), u"a\nb"_s);
    const QList<kode::format::LineChange> made{kode::format::lineDiff({}, u"x\n"_s)};
    QCOMPARE(kode::Comparison::reviewed({}, u"x\n"_s, made, {true}), u"x\n"_s);
}

void TestDocument::marksTheChangedWords()
{
    using namespace Qt::StringLiterals;
    const kode::Comparison::Sides sides{
        kode::Comparison::align(u"int sum = add(a, b);\nkeep\n"_s, u"int total = add(a, c);\nkeep\n"_s)
    };
    const auto texts{[](const QList<kode::Decorations::Span> &spans, QStringView line) {
        QStringList words;
        for (const kode::Decorations::Span &span : spans) {
            words.append(line.sliced(span.start, span.length).toString());
        }
        return words;
    }};
    QCOMPARE(texts(sides.beforeSpans, u"int sum = add(a, b);"), (QStringList{u"sum"_s, u"b"_s}));
    QCOMPARE(texts(sides.afterSpans, u"int total = add(a, c);"), (QStringList{u"total"_s, u"c"_s}));
    // Lines sharing no word: tinted whole, no words marked.
    const kode::Comparison::Sides apart{kode::Comparison::align(u"alpha\n"_s, u"omega\n"_s)};
    QVERIFY(apart.beforeSpans.isEmpty());
    QVERIFY(apart.afterSpans.isEmpty());
}

void TestDocument::keepsAReadOnlyTextAsItIs()
{
    using namespace Qt::StringLiterals;
    kode::TextDocument text;
    text.setReadOnly(true);
    text.setText(u"kept"_s);
    kode::EditorView view;
    view.setDocument(&text);
    view.insert(u"typed"_s);
    text.replace(0, 1, u"x"_s, false, {});
    QCOMPARE(text.text(), u"kept"_s);
    QVERIFY(!text.canUndo());
    QCOMPARE(text.lineNumberText(0), u"1"_s);
}

using namespace Qt::StringLiterals;

namespace
{

const QString conflicted{
    u"top\n<<<<<<< HEAD\nmine\n=======\ntheirs 1\ntheirs 2\n>>>>>>> feature\nmiddle\n<<<<<<< HEAD\nA\n||||||| base\nO\n=======\nB\n>>>>>>> feature\nend\n"_s
};

} // namespace

void TestDocument::readsAMergesConflicts()
{
    kode::Merge merge;
    merge.setText(QUrl{u"file:///a.txt"_s}, conflicted);
    QCOMPARE(merge.count(), 2);
    QCOMPARE(merge.remaining(), 2);
    QVERIFY(merge.hasBase());
    QCOMPARE(merge.currentName(), u"HEAD"_s);
    QCOMPARE(merge.incomingName(), u"feature"_s);
    // Lines face lines: the shorter side padded.
    QCOMPARE(merge.current()->text(), u"top\nmine\n\nmiddle\nA\nend\n"_s);
    QCOMPARE(merge.incoming()->text(), u"top\ntheirs 1\ntheirs 2\nmiddle\nB\nend\n"_s);
    QCOMPARE(merge.base()->text(), u"top\n\n\nmiddle\nO\nend\n"_s);
    QCOMPARE(merge.current()->lineNumberText(2), QString{});
    QCOMPARE(merge.current()->lineNumberText(3), u"3"_s);
    QCOMPARE(merge.result()->text(), conflicted);
    QCOMPARE(merge.paneLine(1), 4);
    QCOMPARE(merge.resultLine(1), 8);
    QCOMPARE(merge.conflictFrom(0, true), 0);
    QCOMPARE(merge.conflictFrom(1, true), 1);
    QCOMPARE(merge.conflictFrom(8, true), 0);
    QCOMPARE(merge.conflictFrom(8, false), 0);
}

void TestDocument::takesAConflictsSides()
{
    kode::Merge merge;
    merge.setText(QUrl{u"file:///a.txt"_s}, conflicted);
    merge.toggle(1, kode::Merge::Incoming);
    merge.toggle(0, kode::Merge::Current);
    QCOMPARE(merge.state(0), kode::Merge::CurrentTaken);
    QCOMPARE(merge.state(1), kode::Merge::IncomingTaken);
    QCOMPARE(merge.remaining(), 0);
    QCOMPARE(merge.result()->text(), u"top\nmine\nmiddle\nB\nend\n"_s);
    merge.toggle(0, kode::Merge::Incoming);
    QCOMPARE(merge.state(0), kode::Merge::BothTaken);
    QCOMPARE(merge.result()->text(), u"top\nmine\ntheirs 1\ntheirs 2\nmiddle\nB\nend\n"_s);
    merge.toggle(0, kode::Merge::Current);
    QCOMPARE(merge.state(0), kode::Merge::IncomingTaken);
    merge.toggle(0, kode::Merge::Incoming);
    QCOMPARE(merge.state(0), kode::Merge::Unresolved);
    merge.acceptAll(kode::Merge::Current | kode::Merge::Incoming);
    QCOMPARE(merge.result()->text(), u"top\nmine\ntheirs 1\ntheirs 2\nmiddle\nA\nB\nend\n"_s);
    merge.acceptAll(0);
    QCOMPARE(merge.result()->text(), conflicted);
    QSignalSpy completed{&merge, &kode::Merge::completed};
    merge.complete();
    QCOMPARE(completed.count(), 1);
    QCOMPARE(completed.first().at(1).toString(), conflicted);
}

void TestDocument::readsAConflictsStateFromItsText()
{
    kode::Merge merge;
    merge.setText(QUrl{u"file:///a.txt"_s}, conflicted);
    merge.toggle(0, kode::Merge::Incoming);
    QCOMPARE(merge.state(0), kode::Merge::IncomingTaken);
    // Undone: the markers again.
    QVERIFY(merge.result()->undo().has_value());
    QCOMPARE(merge.state(0), kode::Merge::Unresolved);
    QCOMPARE(merge.remaining(), 2);
    // Edited by hand inside it; an edit above moves the conflicts after it.
    merge.toggle(1, kode::Merge::Current);
    const qsizetype inMine{merge.result()->text().indexOf(u"mine"_s)};
    merge.result()->replace(inMine, 4, u"ours"_s, false, {});
    QCOMPARE(merge.state(0), kode::Merge::Edited);
    merge.result()->replace(0, 0, u"new\n"_s, false, {});
    QCOMPARE(merge.state(1), kode::Merge::CurrentTaken);
    QCOMPARE(merge.resultLine(1), 9);
    QCOMPARE(merge.remaining(), 0);
}

QTEST_MAIN(TestDocument)
