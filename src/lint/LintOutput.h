#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QList>
#include <QString>

#include <optional>

namespace kode::lint
{

// A file's bytes as the editor shows them: decoded as Document does (UTF-8,
// else the encoding detected: `encoding`), '\n' line ends, no byte order
// mark; `format` how they were (CrLf, ByteOrderMark), to write them back so.
struct SourceText {
    QString text;
    // Empty: UTF-8.
    QString encoding;
    quint64 format{0U};
};
inline constexpr quint64 CrLf{1U << 0U};
inline constexpr quint64 ByteOrderMark{1U << 1U};
[[nodiscard]] SourceText sourceText(QByteArrayView bytes);
// None: the text has a character its encoding cannot hold.
[[nodiscard]] std::optional<QByteArray> sourceBytes(const QString &text, const SourceText &as);

// `count` characters of `file` from `start` replaced by `text`.
struct FileEdit {
    QString file;
    QString text;
    qsizetype start{0};
    qsizetype count{0};
};

// A problem a linter found in characters [start, end) of `file`, and its
// fix (none: empty), as edits to one or more files.
struct Finding {
    // The protocol's severities, as diagnostics'.
    static constexpr qint64 Error{1};
    static constexpr qint64 Warning{2};
    static constexpr qint64 Information{3};
    static constexpr qint64 Hint{4};

    QString file;
    QString message;
    // The linter, its check and the check's page.
    QString source;
    QString code;
    QString link;
    QList<FileEdit> fix;
    // Its line (0-based), as it was and as the fix leaves it (describe()).
    QString lineText;
    QString fixedLine;
    qsizetype line{0};
    qsizetype column{0};
    qsizetype start{0};
    qsizetype end{0};
    qint64 severity{Warning};
};

// A linter's findings for one run, and the hashes of the files they point into.
struct Parsed {
    QList<Finding> findings;
    QHash<QString, size_t> hashes;
};

// The files a linter's output points into, read once each (UTF-8): their
// text, and positions in it from the units linters give.
class Sources
{
public:
    // A file's bytes as the linter read them (a test's, or read from disk);
    // its text as the editor shows it (sourceText()).
    void set(const QString &file, QByteArray bytes);
    [[nodiscard]] const QString &text(const QString &file);
    // The character at a UTF-8 byte offset.
    [[nodiscard]] qsizetype fromByte(const QString &file, qsizetype offset);
    // The character at a 1-based line and column (in characters).
    [[nodiscard]] qsizetype fromLineColumn(const QString &file, qsizetype line, qsizetype column);
    // The character at an offset in the file's characters as read (its '\r's counted, not a byte order mark).
    [[nodiscard]] qsizetype fromCharacter(const QString &file, qsizetype offset);
    // Each file read so far and a hash of its text (UTF-8): a fix is made
    // only on a file still as it was.
    [[nodiscard]] QHash<QString, size_t> hashes() const;
    // Only the files set: none read from this Mac's disk (a host's).
    void closeToDisk() noexcept { m_flags |= Closed; }

private:
    struct File {
        QByteArray bytes;
        QString text;
        // Where each line starts, in bytes and in characters.
        QList<qsizetype> byteLines;
        QList<qsizetype> charLines;
        QString encoding;
        quint64 format{0U};
    };
    File &file(const QString &path);

    static constexpr quint64 Closed{1U << 0U};

    QHash<QString, File> m_files;
    quint64 m_flags{0U};
};

// clang-tidy's --export-fixes YAML.
[[nodiscard]] QList<Finding> clangTidyFindings(QByteArrayView yaml, Sources &sources);
// qmllint's --json output.
[[nodiscard]] QList<Finding> qmllintFindings(QByteArrayView json, Sources &sources);
// ruff check --output-format=json.
[[nodiscard]] QList<Finding> ruffFindings(QByteArrayView json, Sources &sources);
// eslint --format json.
[[nodiscard]] QList<Finding> eslintFindings(QByteArrayView json, Sources &sources);
// shellcheck -f json1; its file names relative to `folder`.
[[nodiscard]] QList<Finding> shellcheckFindings(QByteArrayView json, const QString &folder, Sources &sources);
// Lines as compilers write them: "file:line[:column]: severity: message [code]",
// relative names from `folder`; `source` names the linter.
[[nodiscard]] QList<Finding>
compilerFindings(QByteArrayView output, const QString &folder, const QString &source, Sources &sources);
// A QML module's qmllint options as its build runs them (CMake's
// `.rcc/qmllint/<target>.rsp`: one argument a line): its files, and the rest
// (import paths, resources), the output's options left out.
struct QmllintModule {
    QStringList files;
    QStringList options;
};
[[nodiscard]] QmllintModule qmllintModule(QByteArrayView responseFile);

// Fills `finding`'s line, and that line as its fix leaves it.
void describe(Finding &finding, Sources &sources);
// clang-tidy's page for a check.
[[nodiscard]] QString clangTidyLink(const QString &check);

} // namespace kode::lint
