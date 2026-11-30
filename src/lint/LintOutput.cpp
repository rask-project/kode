#include "LintOutput.h"

#include "TextCodec.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <ranges>

using namespace Qt::StringLiterals;

namespace kode::lint
{

namespace
{

// Larger files are not read to place findings.
constexpr qint64 maxFileSize{qint64{64} * 1024 * 1024};

// A YAML scalar as LLVM writes them: plain, '…' ('' a quote) or "…" (C escapes).
QString scalar(QByteArrayView value)
{
    value = value.trimmed();
    if (value.size() >= 2 && value.front() == '\'' && value.back() == '\'') {
        return QString::fromUtf8(value.sliced(1, value.size() - 2)).replace(u"''"_s, u"'"_s);
    }
    if (value.size() < 2 || value.front() != '"' || value.back() != '"') {
        return QString::fromUtf8(value);
    }
    QByteArray bytes;
    const QByteArrayView inner{value.sliced(1, value.size() - 2)};
    for (qsizetype index{0}; index < inner.size(); ++index) {
        const char character{inner.at(index)};
        if (character != '\\' || index + 1 >= inner.size()) {
            bytes.append(character);
            continue;
        }
        const char escaped{inner.at(++index)};
        switch (escaped) {
        case 'n':
            bytes.append('\n');
            break;
        case 't':
            bytes.append('\t');
            break;
        case 'r':
            bytes.append('\r');
            break;
        case '0':
            bytes.append('\0');
            break;
        case 'x':
            bytes.append(static_cast<char>(inner.sliced(index + 1, 2).toUInt(nullptr, 16)));
            index += 2;
            break;
        default:
            bytes.append(escaped);
            break;
        }
    }
    return QString::fromUtf8(bytes);
}

qint64 severityOf(QStringView level)
{
    if (level.compare(u"error", Qt::CaseInsensitive) == 0 || level.compare(u"fatal", Qt::CaseInsensitive) == 0 ||
        level.compare(u"critical", Qt::CaseInsensitive) == 0) {
        return Finding::Error;
    }
    if (level.compare(u"info", Qt::CaseInsensitive) == 0 || level.compare(u"note", Qt::CaseInsensitive) == 0) {
        return Finding::Information;
    }
    if (level.compare(u"style", Qt::CaseInsensitive) == 0 || level.compare(u"remark", Qt::CaseInsensitive) == 0) {
        return Finding::Hint;
    }
    return Finding::Warning;
}

// The lines of `text`, without their '\n'.
QList<QByteArrayView> linesOf(QByteArrayView text)
{
    QList<QByteArrayView> lines;
    qsizetype start{0};
    while (start < text.size()) {
        const qsizetype newline{text.indexOf('\n', start)};
        const qsizetype end{newline < 0 ? text.size() : newline};
        lines.append(text.sliced(start, end - start));
        start = end + 1;
    }
    return lines;
}

QString absoluteIn(const QString &folder, const QString &file)
{
    return QDir::cleanPath(QDir::isAbsolutePath(file) ? file : QDir{folder}.filePath(file));
}

// clang-tidy's YAML, one line at a time: the keys it writes, by indentation.
class ClangTidyReader
{
public:
    explicit ClangTidyReader(Sources &sources) : m_sources{&sources} {}

    void line(QByteArrayView text)
    {
        const QByteArrayView trimmed{text.trimmed()};
        const qsizetype indent{text.indexOf(trimmed.isEmpty() ? QByteArrayView{" "} : trimmed.first(1))};
        const bool item{trimmed.startsWith("- ")};
        const QByteArrayView entry{item ? trimmed.sliced(2) : trimmed};
        const qsizetype colon{entry.indexOf(':')};
        if (colon < 0) {
            return;
        }
        const QByteArrayView key{entry.first(colon)};
        const QByteArrayView value{entry.sliced(colon + 1)};
        // A diagnostic starts at its list item; its notes are skipped (they point anywhere).
        if (key == "DiagnosticName") {
            flush();
            m_current = Raw{};
            m_current.code = scalar(value);
            m_diagnosticIndent = indent;
            m_flags &= ~InNotes;
            return;
        }
        if (indent <= m_diagnosticIndent + 2 && !item && key != "DiagnosticName") {
            m_flags = key == "Notes" ? (m_flags | InNotes) : (m_flags & ~InNotes);
        }
        if ((m_flags & InNotes) != 0U || m_current.code.isEmpty()) {
            return;
        }
        if (key == "Level") {
            m_current.level = scalar(value);
        } else if (key == "BuildDirectory") {
            m_current.directory = scalar(value);
        } else if (key == "Message") {
            m_current.message = scalar(value);
        } else if (key == "FilePath" && item) {
            m_current.edits.append(FileEdit{});
            m_current.edits.last().file = scalar(value);
        } else if (key == "FilePath") {
            m_current.file = scalar(value);
        } else if (key == "FileOffset") {
            m_current.offset = scalar(value).toLongLong();
        } else if (key == "Offset" && !m_current.edits.isEmpty()) {
            m_current.edits.last().start = scalar(value).toLongLong();
        } else if (key == "Length" && !m_current.edits.isEmpty()) {
            m_current.edits.last().count = scalar(value).toLongLong();
        } else if (key == "ReplacementText" && !m_current.edits.isEmpty()) {
            m_current.edits.last().text = scalar(value);
        }
    }

    QList<Finding> finish()
    {
        flush();
        return std::move(m_findings);
    }

private:
    static constexpr quint64 InNotes{1U << 0U};

    // Byte offsets until placed in the files' characters.
    struct Raw {
        QString code;
        QString level;
        QString message;
        QString file;
        // A relative FilePath is from here (the compilation database's directory).
        QString directory;
        QList<FileEdit> edits;
        qsizetype offset{0};
    };

    void flush()
    {
        if (m_current.code.isEmpty() || m_current.file.isEmpty()) {
            return;
        }
        const QString file{absoluteIn(m_current.directory, m_current.file)};
        const qsizetype start{m_sources->fromByte(file, m_current.offset)};
        Finding finding{
            .file = file,
            .message = m_current.message,
            .source = u"clang-tidy"_s,
            .code = m_current.code,
            .link = clangTidyLink(m_current.code),
            .fix = {},
            .lineText = {},
            .fixedLine = {},
            .line = 0,
            .column = 0,
            .start = start,
            .end = start,
            .severity = severityOf(m_current.level),
        };
        for (const FileEdit &edit : std::as_const(m_current.edits)) {
            const QString target{absoluteIn(m_current.directory, edit.file)};
            const qsizetype from{m_sources->fromByte(target, edit.start)};
            const qsizetype to{m_sources->fromByte(target, edit.start + edit.count)};
            finding.fix.append({.file = target, .text = edit.text, .start = from, .count = to - from});
        }
        m_findings.append(std::move(finding));
        m_current = Raw{};
    }

    QList<Finding> m_findings;
    Raw m_current;
    Sources *m_sources{nullptr};
    qsizetype m_diagnosticIndent{0};
    quint64 m_flags{0U};
};

} // namespace

SourceText sourceText(QByteArrayView bytes)
{
    SourceText source;
    if (bytes.startsWith("\xEF\xBB\xBF")) {
        source.format |= ByteOrderMark;
        bytes = bytes.sliced(3);
    }
    if (codec::isUtf8Prefix(bytes)) {
        source.text = QString::fromUtf8(bytes);
    } else if (const auto decoded{codec::decodeFile(bytes.toByteArray())}) {
        source.text = decoded->text;
        source.encoding = decoded->format.encoding;
    }
    if (source.text.contains(u"\r\n"_s)) {
        source.format |= CrLf;
        source.text.replace(u"\r\n"_s, u"\n"_s);
    }
    return source;
}

std::optional<QByteArray> sourceBytes(const QString &text, const SourceText &as)
{
    const QString lines{(as.format & CrLf) != 0U ? QString{text}.replace(u'\n', u"\r\n"_s) : text};
    if (!as.encoding.isEmpty()) {
        return codec::encode(lines, codec::Format{.encoding = as.encoding, .byteOrderMark = {}});
    }
    QByteArray bytes{(as.format & ByteOrderMark) != 0U ? QByteArray{"\xEF\xBB\xBF"} : QByteArray{}};
    bytes.append(lines.toUtf8());
    return bytes;
}

void Sources::set(const QString &file, QByteArray bytes)
{
    File entry{.bytes = std::move(bytes), .text = {}, .byteLines = {0}, .charLines = {0}, .format = 0U};
    SourceText source{sourceText(entry.bytes)};
    entry.text = std::move(source.text);
    entry.encoding = std::move(source.encoding);
    entry.format = source.format;
    for (qsizetype index{0}; index < entry.bytes.size(); ++index) {
        if (entry.bytes.at(index) == '\n') {
            entry.byteLines.append(index + 1);
        }
    }
    for (qsizetype index{0}; index < entry.text.size(); ++index) {
        if (entry.text.at(index) == u'\n') {
            entry.charLines.append(index + 1);
        }
    }
    m_files.insert(file, std::move(entry));
}

Sources::File &Sources::file(const QString &path)
{
    const auto found{m_files.find(path)};
    if (found != m_files.end()) {
        return *found;
    }
    QFile file{path};
    QByteArray bytes;
    if ((m_flags & Closed) == 0U && file.size() <= maxFileSize && file.open(QIODevice::ReadOnly)) {
        bytes = file.readAll();
    }
    set(path, std::move(bytes));
    return *m_files.find(path);
}

const QString &Sources::text(const QString &file)
{
    return this->file(file).text;
}

qsizetype Sources::fromByte(const QString &file, qsizetype offset)
{
    const File &entry{this->file(file)};
    offset = std::clamp(offset, qsizetype{0}, entry.bytes.size());
    // The line it is on, then its characters before it on that line.
    const auto after{std::ranges::upper_bound(entry.byteLines, offset)};
    const auto line{std::max(qsizetype{0}, (after - entry.byteLines.begin()) - 1)};
    // The first line's past the byte order mark; a line's end before its '\r'.
    const qsizetype bom{line == 0 && (entry.format & ByteOrderMark) != 0U ? qsizetype{3} : qsizetype{0}};
    const qsizetype lineStart{std::min(entry.byteLines.at(line) + bom, std::max(offset, entry.byteLines.at(line)))};
    QByteArrayView before{QByteArrayView{entry.bytes}.sliced(lineStart, std::max(offset, lineStart) - lineStart)};
    if ((entry.format & CrLf) != 0U && before.endsWith('\r') && offset < entry.bytes.size() &&
        entry.bytes.at(offset) == '\n') {
        before.chop(1);
    }
    const QString text{
        entry.encoding.isEmpty() ? QString::fromUtf8(before)
                                 : codec::decode(before.toByteArray(), entry.encoding).value_or(QString{})
    };
    return entry.charLines.value(line) + text.size();
}

qsizetype Sources::fromLineColumn(const QString &file, qsizetype line, qsizetype column)
{
    const File &entry{this->file(file)};
    if (entry.charLines.isEmpty()) {
        return 0;
    }
    const qsizetype index{std::clamp(line - 1, qsizetype{0}, entry.charLines.size() - 1)};
    const qsizetype start{entry.charLines.at(index)};
    const qsizetype end{index + 1 < entry.charLines.size() ? entry.charLines.at(index + 1) : entry.text.size() + 1};
    return std::clamp(start + column - 1, start, std::max(start, end - 1));
}

qsizetype Sources::fromCharacter(const QString &file, qsizetype offset)
{
    const File &entry{this->file(file)};
    if ((entry.format & CrLf) == 0U || entry.charLines.isEmpty()) {
        return std::clamp(offset, qsizetype{0}, entry.text.size());
    }
    // Line i starts i characters later in the text with its '\r's.
    const auto lines{std::views::iota(qsizetype{0}, entry.charLines.size())};
    const auto after{std::ranges::upper_bound(lines, offset, {}, [&entry](qsizetype line) {
        return entry.charLines.at(line) + line;
    })};
    const qsizetype next{after == lines.end() ? entry.charLines.size() : *after};
    const qsizetype line{std::max(qsizetype{0}, next - 1)};
    const qsizetype end{line + 1 < entry.charLines.size() ? entry.charLines.at(line + 1) - 1 : entry.text.size()};
    return std::clamp(offset - line, entry.charLines.at(line), std::max(entry.charLines.at(line), end));
}

QHash<QString, size_t> Sources::hashes() const
{
    QHash<QString, size_t> hashes;
    for (auto file{m_files.cbegin()}; file != m_files.cend(); ++file) {
        hashes.insert(file.key(), qHash(file->text.toUtf8()));
    }
    return hashes;
}

QmllintModule qmllintModule(QByteArrayView responseFile)
{
    QmllintModule module;
    const QStringList lines{QString::fromUtf8(responseFile).split(u'\n', Qt::SkipEmptyParts)};
    for (qsizetype index{0}; index < lines.size(); ++index) {
        const QString &line{lines.at(index)};
        if (line == u"--json"_s) {
            // Its output file follows.
            ++index;
        } else if (line.endsWith(u".qml"_s) && !line.startsWith(u'-')) {
            module.files.append(line);
        } else {
            module.options.append(line);
        }
    }
    return module;
}

void describe(Finding &finding, Sources &sources)
{
    const QString &text{sources.text(finding.file)};
    const qsizetype at{std::clamp(finding.start, qsizetype{0}, text.size())};
    finding.line = text.first(at).count(u'\n');
    // lastIndexOf() from -1 would search from the end.
    const qsizetype start{at == 0 ? 0 : text.lastIndexOf(u'\n', at - 1) + 1};
    const qsizetype newline{text.indexOf(u'\n', at)};
    const qsizetype end{newline < 0 ? text.size() : newline};
    const QString line{text.sliced(start, end - start)};
    QString fixed{line};
    // Its edits on that line, from the last.
    QList<FileEdit> edits{finding.fix};
    std::ranges::sort(edits, std::ranges::greater{}, &FileEdit::start);
    for (const FileEdit &edit : std::as_const(edits)) {
        if (edit.file == finding.file && edit.start >= start && edit.start + edit.count <= end) {
            fixed.replace(edit.start - start, edit.count, edit.text);
        }
    }
    finding.column = at - start;
    finding.lineText = line.trimmed();
    finding.fixedLine = fixed.replace(u'\n', u" ⏎ "_s).trimmed();
}

QString clangTidyLink(const QString &check)
{
    // Its group is the name's first part: readability-braces-… → readability/braces-….
    if (check.startsWith(u"clang-diagnostic-"_s)) {
        return {};
    }
    const qsizetype dash{check.startsWith(u"clang-analyzer-"_s) ? qsizetype{14} : check.indexOf(u'-')};
    if (dash <= 0) {
        return {};
    }
    return u"https://clang.llvm.org/extra/clang-tidy/checks/%1/%2.html"_s.arg(
        check.first(dash),
        check.sliced(dash + 1)
    );
}

QList<Finding> clangTidyFindings(QByteArrayView yaml, Sources &sources)
{
    ClangTidyReader reader{sources};
    for (const QByteArrayView line : linesOf(yaml)) {
        reader.line(line);
    }
    return reader.finish();
}

namespace
{

// A qmllint warning's fix: its first suggestion that edits text, its
// `documentEdits` (Qt 6.10 on), else the replacement it holds itself.
QList<FileEdit> qmllintFix(const QJsonArray &suggestions, const QString &path, Sources &sources)
{
    const auto edit{[&path, &sources](const QJsonValue &place, const QJsonValue &from) {
        const QString target{from[u"filename"_s].toString()};
        const QString file{target.isEmpty() ? path : absoluteIn(QFileInfo{path}.path(), target)};
        const qsizetype offset{place[u"charOffset"_s].toInteger()};
        const qsizetype start{sources.fromCharacter(file, offset)};
        return FileEdit{
            .file = file,
            .text = from[u"replacement"_s].toString(),
            .start = start,
            .count = sources.fromCharacter(file, offset + place[u"length"_s].toInteger()) - start,
        };
    }};
    for (const auto &suggestion : suggestions) {
        const QJsonArray edits = suggestion[u"documentEdits"_s].toArray();
        if (!edits.isEmpty()) {
            QList<FileEdit> fix;
            std::ranges::transform(edits, std::back_inserter(fix), [&edit](const QJsonValue &each) {
                return edit(each[u"location"_s], each);
            });
            return fix;
        }
        if (suggestion[u"replacement"_s].isString() && suggestion[u"charOffset"_s].isDouble()) {
            return {edit(suggestion, suggestion)};
        }
    }
    return {};
}

} // namespace

QList<Finding> qmllintFindings(QByteArrayView json, Sources &sources)
{
    QList<Finding> findings;
    const QJsonArray files = QJsonDocument::fromJson(json.toByteArray()).object().value(u"files"_s).toArray();
    for (const auto &file : files) {
        const QString path{file[u"filename"_s].toString()};
        for (const auto &warning : file[u"warnings"_s].toArray()) {
            const QString id{warning[u"id"_s].toString()};
            const qsizetype start{
                warning[u"charOffset"_s].isDouble()
                    ? sources.fromCharacter(path, warning[u"charOffset"_s].toInteger())
                    : sources.fromLineColumn(path, warning[u"line"_s].toInteger(1), warning[u"column"_s].toInteger(1))
            };
            Finding finding{
                .file = path,
                .message = warning[u"message"_s].toString(),
                .source = u"qmllint"_s,
                .code = id,
                .link =
                    id.isEmpty() ? QString{} : u"https://doc.qt.io/qt-6/qmllint-warnings-and-errors-%1.html"_s.arg(id),
                .fix = {},
                .lineText = {},
                .fixedLine = {},
                .line = 0,
                .column = 0,
                .start = start,
                .end = start + warning[u"length"_s].toInteger(),
                .severity = severityOf(warning[u"type"_s].toString()),
            };
            finding.fix = qmllintFix(warning[u"suggestions"_s].toArray(), path, sources);
            findings.append(std::move(finding));
        }
    }
    return findings;
}

QList<Finding> ruffFindings(QByteArrayView json, Sources &sources)
{
    QList<Finding> findings;
    const QJsonArray items = QJsonDocument::fromJson(json.toByteArray()).array();
    for (const auto &item : items) {
        const QString path{item[u"filename"_s].toString()};
        const auto at{[&sources, &path](const QJsonValue &location) {
            return sources.fromLineColumn(path, location[u"row"_s].toInteger(1), location[u"column"_s].toInteger(1));
        }};
        Finding finding{
            .file = path,
            .message = item[u"message"_s].toString(),
            .source = u"ruff"_s,
            .code = item[u"code"_s].toString(),
            .link = item[u"url"_s].toString(),
            .fix = {},
            .lineText = {},
            .fixedLine = {},
            .line = 0,
            .column = 0,
            .start = at(item[u"location"_s]),
            .end = at(item[u"end_location"_s]),
            // ruff calls every rule an error; most are style.
            .severity = item[u"code"_s].toString().startsWith(u"E9"_s) ? Finding::Error : Finding::Warning,
        };
        for (const auto &edit : item[u"fix"_s][u"edits"_s].toArray()) {
            const qsizetype from{at(edit[u"location"_s])};
            finding.fix.append({
                .file = path,
                .text = edit[u"content"_s].toString(),
                .start = from,
                .count = at(edit[u"end_location"_s]) - from,
            });
        }
        findings.append(std::move(finding));
    }
    return findings;
}

QList<Finding> eslintFindings(QByteArrayView json, Sources &sources)
{
    QList<Finding> findings;
    const QJsonArray results = QJsonDocument::fromJson(json.toByteArray()).array();
    for (const auto &result : results) {
        const QString path{result[u"filePath"_s].toString()};
        const auto at{[&sources, &path](const QJsonValue &line, const QJsonValue &column) {
            return sources.fromLineColumn(path, line.toInteger(1), column.toInteger(1));
        }};
        for (const auto &message : result[u"messages"_s].toArray()) {
            const QString rule{message[u"ruleId"_s].toString()};
            // Without a rule and not fatal (a parse error): a note, as "File ignored".
            if (rule.isEmpty() && !message[u"fatal"_s].toBool()) {
                continue;
            }
            const qsizetype start{at(message[u"line"_s], message[u"column"_s])};
            Finding finding{
                .file = path,
                .message = message[u"message"_s].toString(),
                .source = u"eslint"_s,
                .code = rule,
                // A plugin's rule ("react/jsx-key") has its page elsewhere.
                .link = rule.isEmpty() || rule.contains(u'/') ? QString{}
                                                              : u"https://eslint.org/docs/latest/rules/%1"_s.arg(rule),
                .fix = {},
                .lineText = {},
                .fixedLine = {},
                .line = 0,
                .column = 0,
                .start = start,
                .end = message[u"endLine"_s].isDouble() ? at(message[u"endLine"_s], message[u"endColumn"_s]) : start,
                .severity = message[u"severity"_s].toInteger() == 2 ? Finding::Error : Finding::Warning,
            };
            const QJsonArray range = message[u"fix"_s][u"range"_s].toArray();
            if (range.size() == 2) {
                const qsizetype from{sources.fromCharacter(path, range.at(0).toInteger())};
                finding.fix.append({
                    .file = path,
                    .text = message[u"fix"_s][u"text"_s].toString(),
                    .start = from,
                    .count = sources.fromCharacter(path, range.at(1).toInteger()) - from,
                });
            }
            findings.append(std::move(finding));
        }
    }
    return findings;
}

QList<Finding> shellcheckFindings(QByteArrayView json, const QString &folder, Sources &sources)
{
    QList<Finding> findings;
    const QJsonArray comments = QJsonDocument::fromJson(json.toByteArray()).object().value(u"comments"_s).toArray();
    for (const auto &comment : comments) {
        const QString path{absoluteIn(folder, comment[u"file"_s].toString())};
        const auto at{[&sources, &path](const QJsonValue &place, const QString &line, const QString &column) {
            return sources.fromLineColumn(path, place[line].toInteger(1), place[column].toInteger(1));
        }};
        const QString code{u"SC%1"_s.arg(comment[u"code"_s].toInteger())};
        Finding finding{
            .file = path,
            .message = comment[u"message"_s].toString(),
            .source = u"shellcheck"_s,
            .code = code,
            .link = u"https://www.shellcheck.net/wiki/%1"_s.arg(code),
            .fix = {},
            .lineText = {},
            .fixedLine = {},
            .line = 0,
            .column = 0,
            .start = at(comment, u"line"_s, u"column"_s),
            .end = at(comment, u"endLine"_s, u"endColumn"_s),
            .severity = severityOf(comment[u"level"_s].toString()),
        };
        for (const auto &replacement : comment[u"fix"_s][u"replacements"_s].toArray()) {
            const qsizetype from{at(replacement, u"line"_s, u"column"_s)};
            finding.fix.append({
                .file = path,
                .text = replacement[u"replacement"_s].toString(),
                .start = from,
                .count = at(replacement, u"endLine"_s, u"endColumn"_s) - from,
            });
        }
        findings.append(std::move(finding));
    }
    return findings;
}

QList<Finding> compilerFindings(QByteArrayView output, const QString &folder, const QString &source, Sources &sources)
{
    static const QRegularExpression pattern{
        uR"(^(.+?):(\d+):(?:(\d+):)?\s*(?:(error|warning|note|info|information|style|hint|fatal error)\s*:)?\s*(.+?)(?:\s+\[([^\]]+)\])?\s*$)"_s
    };
    QList<Finding> findings;
    for (const QByteArrayView line : linesOf(output)) {
        const QRegularExpressionMatch match{pattern.match(QString::fromUtf8(line))};
        if (!match.hasMatch() || match.captured(4) == u"note"_s) {
            continue;
        }
        const QString path{absoluteIn(folder, match.captured(1))};
        const qsizetype start{sources.fromLineColumn(
            path,
            match.captured(2).toLongLong(),
            match.captured(3).isEmpty() ? 1 : match.captured(3).toLongLong()
        )};
        findings.append({
            .file = path,
            .message = match.captured(5),
            .source = source,
            .code = match.captured(6),
            .link = {},
            .fix = {},
            .lineText = {},
            .fixedLine = {},
            .line = 0,
            .column = 0,
            .start = start,
            .end = start,
            .severity = match.captured(4).isEmpty() ? Finding::Warning : severityOf(match.captured(4)),
        });
    }
    return findings;
}

} // namespace kode::lint
