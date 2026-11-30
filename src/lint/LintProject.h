#pragma once

#include "LintOutput.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QLatin1StringView>
#include <QList>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>

using namespace Qt::StringLiterals;

// What linting a project needs on this Mac and on a host alike: the table
// of linters, reading a project's files about itself, a linter's output.
namespace kode::lint
{

// How a linter's output is read.
enum class Output : quint8 {
    ClangTidy,
    Qmllint,
    Ruff,
    Shellcheck,
    // Lines as compilers write them (a custom linter's).
    Compiler,
};

// A linter of the table: what it lints (KSyntaxHighlighting's names and
// file patterns), its arguments ({file}, {build}, {temp}, {sysroot}), how
// its output reads, how to install it.
struct Tool {
    QLatin1StringView name;
    QLatin1StringView languages;
    QLatin1StringView syntaxes;
    QLatin1StringView patterns;
    QLatin1StringView arguments;
    QLatin1StringView install;
    QLatin1StringView note;
};

inline constexpr std::array toolTable{
    // The files of compile_commands.json, not patterns.
    Tool{
        .name = "clang-tidy"_L1,
        .languages = "C, C++, Objective-C"_L1,
        .syntaxes = "C;C++;Objective-C;Objective-C++"_L1,
        .patterns = {},
        .arguments = "-p {build} --quiet --export-fixes={temp} {sysroot} {file}"_L1,
        .install = "brew install llvm"_L1,
        .note = "Needs the project's compile_commands.json (CMake: CMAKE_EXPORT_COMPILE_COMMANDS)"_L1,
    },
    Tool{
        .name = "qmllint"_L1,
        .languages = "QML"_L1,
        .syntaxes = "QML"_L1,
        .patterns = "*.qml"_L1,
        .arguments = "--json - {imports} {file}"_L1,
        .install = {},
        .note = "Comes with Qt: add Qt's bin folder to the search folders in Language Servers"_L1,
    },
    Tool{
        .name = "ruff"_L1,
        .languages = "Python"_L1,
        .syntaxes = "Python"_L1,
        .patterns = "*.py *.pyi"_L1,
        .arguments = "check --output-format=json --no-cache {file}"_L1,
        .install = "brew install ruff"_L1,
        .note = {},
    },
    Tool{
        .name = "shellcheck"_L1,
        .languages = "Bash, sh"_L1,
        .syntaxes = "Bash"_L1,
        .patterns = "*.sh *.bash"_L1,
        .arguments = "-f json1 {file}"_L1,
        .install = "brew install shellcheck"_L1,
        .note = {},
    },
};

// How the table's `tool`th linter's output reads (-1: a custom one's, compiler lines).
[[nodiscard]] Output outputOf(qsizetype tool);
[[nodiscard]] QStringList words(QLatin1StringView text, char separator);
[[nodiscard]] bool under(const QString &file, const QString &folder);
[[nodiscard]] bool matches(const QString &name, const QStringList &patterns);
// A C or C++ header: linted alone with the flags clang-tidy infers from a source like it.
[[nodiscard]] bool isHeader(const QString &name);
// The fix's edits to one file, from the last: each applied to the text before it.
[[nodiscard]] QString applied(QString text, QList<FileEdit> edits);
// Where `at` is once `edits` (sorted, disjoint) are made.
[[nodiscard]] qsizetype movedThrough(const QList<FileEdit> &edits, qsizetype at);
// A project's git submodules: the folders under `root` its .gitmodules names.
[[nodiscard]] QStringList submodulesIn(QByteArrayView gitmodules, const QString &root);
// The sources of a compile_commands.json under `root` (not in `skipped`), once
// each; `local`: as the file system has them (links resolved), else as written.
[[nodiscard]] QStringList
databaseFilesIn(QByteArrayView json, const QString &root, const QStringList &skipped, bool local);
// `file`'s linter's output read into findings; `file` read too, so it has a
// hash without findings. `fileBytes`: its bytes, read elsewhere (a host's):
// then no other file is read.
[[nodiscard]] Parsed parse(
    Output output,
    const QByteArray &bytes,
    const QString &file,
    const QString &name,
    const std::optional<QByteArray> &fileBytes = std::nullopt
);

} // namespace kode::lint
