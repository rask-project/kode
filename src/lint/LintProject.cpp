#include "LintProject.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace kode::lint
{

Output outputOf(qsizetype tool)
{
    static constexpr std::array
        outputs{Output::ClangTidy, Output::Qmllint, Output::Ruff, Output::Shellcheck, Output::Eslint};
    return tool >= 0 && tool < qsizetype{outputs.size()} ? outputs.at(static_cast<std::size_t>(tool))
                                                         : Output::Compiler;
}

QStringList words(QLatin1StringView text, char separator)
{
    return QString{text}.split(QLatin1Char{separator}, Qt::SkipEmptyParts);
}

bool under(const QString &file, const QString &folder)
{
    return !folder.isEmpty() && file.startsWith(folder + u'/');
}

bool isHeader(const QString &name)
{
    static constexpr std::array extensions{".h"_L1, ".hh"_L1, ".hpp"_L1, ".hxx"_L1, ".h++"_L1};
    return std::ranges::any_of(extensions, [&name](QLatin1StringView extension) {
        return name.endsWith(extension, Qt::CaseInsensitive);
    });
}

bool matches(const QString &name, const QStringList &patterns)
{
    return std::ranges::any_of(patterns, [&name](const QString &pattern) { return QDir::match(pattern, name); });
}

// The fix's edits to one file, from the last: each applied to the text before it.
QString applied(QString text, QList<FileEdit> edits)
{
    std::ranges::sort(edits, std::ranges::greater{}, &FileEdit::start);
    for (const FileEdit &edit : std::as_const(edits)) {
        text.replace(edit.start, edit.count, edit.text);
    }
    return text;
}

// Where `at` goes after `edits` (sorted, apart) are made.
qsizetype movedThrough(const QList<FileEdit> &edits, qsizetype at)
{
    qsizetype shift{0};
    for (const FileEdit &edit : edits) {
        if (edit.start + edit.count <= at) {
            shift += edit.text.size() - edit.count;
        } else if (edit.start < at) {
            return edit.start + edit.text.size() + shift;
        }
    }
    return at + shift;
}

// The project's git submodules (its .gitmodules' paths): others' code, not linted.
QStringList submodulesIn(QByteArrayView gitmodules, const QString &root)
{
    QStringList folders;
    const QStringList lines{QString::fromUtf8(gitmodules).split(u'\n')};
    for (const QString &line : lines) {
        const QString trimmed{line.trimmed()};
        if (!trimmed.startsWith(u"path"_s)) {
            continue;
        }
        const qsizetype equals{trimmed.indexOf(u'=')};
        if (equals < 0 || trimmed.first(equals).trimmed() != u"path"_s) {
            continue;
        }
        folders.append(QDir::cleanPath(root + u'/' + trimmed.sliced(equals + 1).trimmed()));
    }
    return folders;
}

// The sources of a compilation database under `root` (not in `skipped`), once each.
QStringList databaseFilesIn(QByteArrayView json, const QString &root, const QStringList &skipped, bool local)
{
    QStringList files;
    const QJsonArray entries = QJsonDocument::fromJson(json.toByteArray()).array();
    for (const auto &entry : entries) {
        const QString written{
            QDir::cleanPath(QDir{entry[u"directory"_s].toString()}.absoluteFilePath(entry[u"file"_s].toString()))
        };
        const QString path{local ? QFileInfo{written}.canonicalFilePath() : written};
        const bool skip{std::ranges::any_of(skipped, [&path](const QString &folder) { return under(path, folder); })};
        if (under(path, root) && !skip) {
            files.append(path);
        }
    }
    files.removeDuplicates();
    return files;
}

// `file`'s linter's output read; `file` itself read too, so it has a hash
// even without findings.
Parsed parse(
    Output output,
    const QByteArray &bytes,
    const QString &file,
    const QString &name,
    const std::optional<QByteArray> &fileBytes
)
{
    const QString folder{QFileInfo{file}.path()};
    Sources sources;
    if (fileBytes) {
        sources.set(file, *fileBytes);
        sources.closeToDisk();
    }
    static_cast<void>(sources.text(file));
    QList<Finding> findings;
    switch (output) {
    case Output::ClangTidy:
        findings = clangTidyFindings(bytes, sources);
        break;
    case Output::Qmllint:
        findings = qmllintFindings(bytes, sources);
        break;
    case Output::Ruff:
        findings = ruffFindings(bytes, sources);
        break;
    case Output::Shellcheck:
        findings = shellcheckFindings(bytes, folder, sources);
        break;
    case Output::Eslint:
        findings = eslintFindings(bytes, sources);
        break;
    case Output::Compiler:
        findings = compilerFindings(bytes, folder, name, sources);
        break;
    }
    // Paths as the file system has them (/var is /private/var): a linter may
    // resolve links (clang-tidy's BuildDirectory), the project's root is.
    QHash<QString, QString> canonical;
    const auto real{[&canonical, &fileBytes](const QString &path) {
        auto found{canonical.find(path)};
        if (found == canonical.end()) {
            // A host's paths are not this Mac's.
            const QString resolved{fileBytes ? QString{} : QFileInfo{path}.canonicalFilePath()};
            found = canonical.insert(path, resolved.isEmpty() ? path : resolved);
        }
        return *found;
    }};
    for (Finding &finding : findings) {
        describe(finding, sources);
        finding.file = real(finding.file);
        for (FileEdit &edit : finding.fix) {
            edit.file = real(edit.file);
        }
    }
    QHash<QString, size_t> hashes;
    const QHash<QString, size_t> read{sources.hashes()};
    for (auto hash{read.cbegin()}; hash != read.cend(); ++hash) {
        hashes.insert(real(hash.key()), hash.value());
    }
    return {.findings = std::move(findings), .hashes = std::move(hashes)};
}

} // namespace kode::lint
