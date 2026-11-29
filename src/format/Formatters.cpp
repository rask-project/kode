#include "Formatters.h"

#include "Document.h"
#include "Formatter.h"
#include "LanguageServers.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace kode::format
{

namespace
{

using namespace Qt::StringLiterals;

// A formatter: its program and arguments (split at spaces, each placeholder
// replaced inside one: {file}, {config}, {edition}, {temp}), those added for
// a line range ({first}, {last}), the configuration files it reads (a
// "name:text" counts only holding the text) and how to install it.
// How a formatter takes several line ranges.
enum class Ranges : quint8 {
    // Its range arguments again for each.
    Repeated,
    // One argument, the ranges separated by commas.
    CommaSeparated,
    // One range only: the span of all.
    Single,
};

struct Tool {
    QLatin1StringView name;
    QLatin1StringView languages;
    QLatin1StringView arguments;
    QLatin1StringView range;
    QLatin1StringView configs;
    QLatin1StringView install;
    QLatin1StringView note;
};

constexpr std::array toolTable{
    Tool{
        .name = "clang-format"_L1,
        .languages = "C, C++, Objective-C"_L1,
        .arguments = "--assume-filename={file}"_L1,
        .range = "--lines={first}:{last}"_L1,
        .configs = ".clang-format _clang-format"_L1,
        .install = "brew install clang-format"_L1,
        .note = {},
    },
    // It reads no stdin; its settings found here (it would look beside the temporary file).
    Tool{
        .name = "qmlformat"_L1,
        .languages = "QML"_L1,
        .arguments = "--settings={config} {temp}"_L1,
        .range = {},
        .configs = ".qmlformat.ini"_L1,
        .install = {},
        .note = "Comes with Qt: add Qt's bin folder to the search folders in Language Servers"_L1,
    },
    Tool{
        .name = "ruff"_L1,
        .languages = "Python"_L1,
        .arguments = "format --stdin-filename {file} -"_L1,
        .range = "--range={first}-{last}"_L1,
        .configs = "ruff.toml .ruff.toml pyproject.toml:[tool.ruff"_L1,
        .install = "brew install ruff"_L1,
        .note = {},
    },
    Tool{
        .name = "black"_L1,
        .languages = "Python"_L1,
        .arguments = "-q --stdin-filename {file} -"_L1,
        .range = "--line-ranges={first}-{last}"_L1,
        .configs = "pyproject.toml:[tool.black"_L1,
        .install = "pipx install black"_L1,
        .note = {},
    },
    Tool{
        .name = "prettier"_L1,
        .languages = "JavaScript, TypeScript, JSON, CSS, HTML, YAML, Markdown"_L1,
        .arguments = "--stdin-filepath {file}"_L1,
        .range = {},
        .configs = ".prettierrc .prettierrc.json .prettierrc.yaml .prettierrc.yml .prettierrc.json5 .prettierrc.js "
                   ".prettierrc.cjs .prettierrc.mjs .prettierrc.toml prettier.config.js prettier.config.cjs "
                   "prettier.config.mjs package.json:\"prettier\""_L1,
        .install = "brew install prettier"_L1,
        .note = {},
    },
    Tool{
        .name = "biome"_L1,
        .languages = "JavaScript, TypeScript, JSON, CSS"_L1,
        .arguments = "format --stdin-file-path={file}"_L1,
        .range = {},
        .configs = "biome.json biome.jsonc"_L1,
        .install = "brew install biome"_L1,
        .note = {},
    },
    Tool{
        .name = "swift-format"_L1,
        .languages = "Swift"_L1,
        .arguments = "format --assume-filename {file} -"_L1,
        .range = "--lines {first}:{last}"_L1,
        .configs = ".swift-format"_L1,
        .install = "brew install swift-format"_L1,
        .note = {},
    },
    Tool{
        .name = "shfmt"_L1,
        .languages = "Bash, Zsh"_L1,
        .arguments = "-filename {file}"_L1,
        .range = {},
        .configs = ".editorconfig"_L1,
        .install = "brew install shfmt"_L1,
        .note = {},
    },
    Tool{
        .name = "stylua"_L1,
        .languages = "Lua"_L1,
        .arguments = "--stdin-filepath {file} -"_L1,
        .range = {},
        .configs = "stylua.toml .stylua.toml"_L1,
        .install = "brew install stylua"_L1,
        .note = {},
    },
    Tool{
        .name = "taplo"_L1,
        .languages = "TOML"_L1,
        .arguments = "fmt --stdin-filepath {file} -"_L1,
        .range = {},
        .configs = "taplo.toml .taplo.toml"_L1,
        .install = "brew install taplo"_L1,
        .note = {},
    },
    Tool{
        .name = "gersemi"_L1,
        .languages = "CMake"_L1,
        .arguments = "--stdin-filepath {file} -"_L1,
        .range = "--line-ranges {first}-{last}"_L1,
        .configs = ".gersemirc"_L1,
        .install = "pipx install gersemi"_L1,
        .note = {},
    },
    // On stdin it would parse Rust 2015: the edition is Cargo.toml's, as cargo fmt passes it.
    Tool{
        .name = "rustfmt"_L1,
        .languages = "Rust"_L1,
        .arguments = "--edition={edition}"_L1,
        .range = {},
        .configs = "rustfmt.toml .rustfmt.toml"_L1,
        .install = "brew install rust"_L1,
        .note = {},
    },
    Tool{
        .name = "gofmt"_L1,
        .languages = "Go"_L1,
        .arguments = {},
        .range = {},
        .configs = {},
        .install = "brew install go"_L1,
        .note = {},
    },
    Tool{
        .name = "terraform"_L1,
        .languages = "Terraform"_L1,
        .arguments = "fmt -no-color -"_L1,
        .range = {},
        .configs = {},
        .install = "brew install hashicorp/tap/terraform"_L1,
        .note = {},
    },
    Tool{
        .name = "google-java-format"_L1,
        .languages = "Java"_L1,
        .arguments = "-"_L1,
        .range = "--lines {first}:{last}"_L1,
        .configs = {},
        .install = "brew install google-java-format"_L1,
        .note = {},
    },
    // Kotlin's own style (Meta's is ktfmt's default); .editorconfig over it.
    Tool{
        .name = "ktfmt"_L1,
        .languages = "Kotlin"_L1,
        .arguments = "--kotlinlang-style --enable-editorconfig --stdin-name={file} -"_L1,
        .range = "--lines={first}:{last}"_L1,
        .configs = ".editorconfig"_L1,
        .install = "brew install ktfmt"_L1,
        .note = {},
    },
};

// A syntax (KSyntaxHighlighting's name), its formatters in order, and
// arguments added for it.
struct Language {
    QLatin1StringView syntax;
    QLatin1StringView tools;
    QLatin1StringView extra;
};

constexpr std::array languages{
    Language{.syntax = "C"_L1, .tools = "clang-format"_L1, .extra = {}},
    Language{.syntax = "C++"_L1, .tools = "clang-format"_L1, .extra = {}},
    Language{.syntax = "ISO C++"_L1, .tools = "clang-format"_L1, .extra = {}},
    Language{.syntax = "Objective-C"_L1, .tools = "clang-format"_L1, .extra = {}},
    Language{.syntax = "Objective-C++"_L1, .tools = "clang-format"_L1, .extra = {}},
    Language{.syntax = "QML"_L1, .tools = "qmlformat"_L1, .extra = {}},
    Language{.syntax = "Python"_L1, .tools = "ruff black"_L1, .extra = {}},
    Language{.syntax = "JavaScript"_L1, .tools = "prettier biome"_L1, .extra = {}},
    Language{.syntax = "JavaScript React (JSX)"_L1, .tools = "prettier biome"_L1, .extra = {}},
    Language{.syntax = "TypeScript"_L1, .tools = "prettier biome"_L1, .extra = {}},
    Language{.syntax = "TypeScript React (TSX)"_L1, .tools = "prettier biome"_L1, .extra = {}},
    Language{.syntax = "JSON"_L1, .tools = "prettier biome"_L1, .extra = {}},
    Language{.syntax = "CSS"_L1, .tools = "prettier biome"_L1, .extra = {}},
    Language{.syntax = "SCSS"_L1, .tools = "prettier"_L1, .extra = {}},
    Language{.syntax = "LESSCSS"_L1, .tools = "prettier"_L1, .extra = {}},
    Language{.syntax = "HTML"_L1, .tools = "prettier"_L1, .extra = {}},
    Language{.syntax = "Vue"_L1, .tools = "prettier"_L1, .extra = {}},
    Language{.syntax = "GraphQL"_L1, .tools = "prettier"_L1, .extra = {}},
    Language{.syntax = "YAML"_L1, .tools = "prettier"_L1, .extra = {}},
    Language{.syntax = "Markdown"_L1, .tools = "prettier"_L1, .extra = {}},
    Language{.syntax = "Swift"_L1, .tools = "swift-format"_L1, .extra = {}},
    Language{.syntax = "Bash"_L1, .tools = "shfmt"_L1, .extra = {}},
    // By name only a .zsh is Zsh to it (not .zshrc).
    Language{.syntax = "Zsh"_L1, .tools = "shfmt"_L1, .extra = "-ln zsh"_L1},
    Language{.syntax = "Lua"_L1, .tools = "stylua"_L1, .extra = {}},
    Language{.syntax = "TOML"_L1, .tools = "taplo"_L1, .extra = {}},
    Language{.syntax = "CMake"_L1, .tools = "gersemi"_L1, .extra = {}},
    Language{.syntax = "Rust"_L1, .tools = "rustfmt"_L1, .extra = {}},
    Language{.syntax = "Go"_L1, .tools = "gofmt"_L1, .extra = {}},
    Language{.syntax = "Terraform"_L1, .tools = "terraform"_L1, .extra = {}},
    Language{.syntax = "Java"_L1, .tools = "google-java-format"_L1, .extra = {}},
    Language{.syntax = "Kotlin"_L1, .tools = "ktfmt"_L1, .extra = {}},
};

// Looked for after the search path: swift-format comes with Xcode.
constexpr std::array extraFolders{
    "/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin"_L1,
    "/Library/Developer/CommandLineTools/usr/bin"_L1,
};

// How long saving waits for formatting.
constexpr qint32 saveWaitMs{2000};

// A configuration file larger than this is not read for its text.
constexpr qint64 maxConfigSize{qint64{1024} * 1024};

const Tool *toolNamed(QStringView name)
{
    const auto found{std::ranges::find_if(toolTable, [name](const Tool &tool) { return tool.name == name; })};
    return found != toolTable.cend() ? &*found : nullptr;
}

const Language *languageFor(QStringView syntax)
{
    const auto found{std::ranges::find_if(languages, [syntax](const Language &language) {
        return language.syntax == syntax;
    })};
    return found != languages.cend() ? &*found : nullptr;
}

QStringList words(QLatin1StringView text)
{
    return QString{text}.split(u' ', Qt::SkipEmptyParts);
}

// `config` ("name" or "name:text") in `folder`.
bool hasConfig(const QDir &folder, const QString &config)
{
    const qsizetype colon{config.indexOf(u':')};
    const QString path{folder.filePath(colon < 0 ? config : config.left(colon))};
    const QFileInfo info{path};
    if (!info.isFile()) {
        return false;
    }
    if (colon < 0) {
        return true;
    }
    QFile file{path};
    return info.size() <= maxConfigSize && file.open(QIODevice::ReadOnly) &&
           file.readAll().contains(config.sliced(colon + 1).toUtf8());
}

// The nearest of `configs` from `folder` up, and how many folders up.
struct Found {
    QString path;
    qsizetype depth{0};
};

std::optional<Found> nearestConfig(const QString &folder, QLatin1StringView configs)
{
    const QStringList names{words(configs)};
    if (names.isEmpty() || folder.isEmpty()) {
        return std::nullopt;
    }
    QDir dir{folder};
    for (qsizetype depth{0};; ++depth) {
        const auto found{std::ranges::find_if(names, [&dir](const QString &name) { return hasConfig(dir, name); })};
        if (found != names.cend()) {
            return Found{.path = dir.filePath(found->section(u':', 0, 0)), .depth = depth};
        }
        if (!dir.cdUp()) {
            return std::nullopt;
        }
    }
}

// The edition of the nearest Cargo.toml's package; empty: none.
QString cargoEdition(const QString &folder)
{
    const std::optional<Found> cargo{nearestConfig(folder, "Cargo.toml"_L1)};
    QFile file{cargo ? cargo->path : QString{}};
    if (!cargo || !file.open(QIODevice::ReadOnly)) {
        return {};
    }
    static const QRegularExpression edition{
        uR"re(^\s*edition\s*=\s*"(\d{4})")re"_s,
        QRegularExpression::MultilineOption
    };
    return edition.match(QString::fromUtf8(file.readAll())).captured(1);
}

// The `tool` of `language` to format a file in `folder`: of those found,
// the one whose configuration is nearest, else the first.
const Tool *choose(const Language &language, const QHash<QString, QString> &found, const QString &folder)
{
    const Tool *chosen{nullptr};
    std::optional<qsizetype> nearest;
    for (const QString &name : words(language.tools)) {
        const Tool *const tool{toolNamed(name)};
        if (tool == nullptr || !found.contains(name)) {
            continue;
        }
        const std::optional<Found> config{nearestConfig(folder, tool->configs)};
        if (chosen == nullptr || (config && (!nearest || config->depth < *nearest))) {
            chosen = tool;
            nearest = config ? std::optional{config->depth} : nearest;
        }
    }
    return chosen;
}

// What replaces each placeholder; an argument whose value is empty is left out.
struct Values {
    QString file;
    QString config;
    QString edition;
};

QStringList resolve(const QStringList &arguments, const Values &values)
{
    const std::array<std::pair<QString, const QString *>, 3> placeholders{{
        {u"{file}"_s, &values.file},
        {u"{config}"_s, &values.config},
        {u"{edition}"_s, &values.edition},
    }};
    QStringList resolved;
    for (QString argument : arguments) {
        const bool missing{std::ranges::any_of(placeholders, [&argument](const auto &placeholder) {
            return argument.contains(placeholder.first) && placeholder.second->isEmpty();
        })};
        if (missing) {
            continue;
        }
        for (const auto &[name, value] : placeholders) {
            argument.replace(name, *value);
        }
        resolved.append(std::move(argument));
    }
    return resolved;
}

Ranges rangesOf(const Tool &tool)
{
    if (tool.name == "ruff"_L1) {
        return Ranges::Single;
    }
    return tool.name == "gersemi"_L1 ? Ranges::CommaSeparated : Ranges::Repeated;
}

// `word` for the 0-based `lines`: {first} and {last} 1-based.
QString forLines(QString word, TextDocument::Lines lines)
{
    return word.replace(u"{first}"_s, QString::number(lines.first + 1))
        .replace(u"{last}"_s, QString::number(lines.last + 1));
}

// The tool's arguments for `ranges` (sorted; none: all of it).
QStringList rangeArguments(const Tool &tool, const QList<TextDocument::Lines> &ranges)
{
    const QStringList template_{words(tool.range)};
    if (ranges.isEmpty() || template_.isEmpty()) {
        return {};
    }
    QStringList arguments;
    switch (rangesOf(tool)) {
    case Ranges::Single:
        std::ranges::transform(template_, std::back_inserter(arguments), [&ranges](const QString &word) {
            return forLines(word, {.first = ranges.first().first, .last = ranges.last().last});
        });
        break;
    case Ranges::Repeated:
        for (const TextDocument::Lines &lines : ranges) {
            std::ranges::transform(template_, std::back_inserter(arguments), [lines](const QString &word) {
                return forLines(word, lines);
            });
        }
        break;
    case Ranges::CommaSeparated:
        std::ranges::transform(template_, std::back_inserter(arguments), [&ranges](const QString &word) {
            if (!word.contains(u"{first}"_s)) {
                return word;
            }
            QStringList each;
            std::ranges::transform(ranges, std::back_inserter(each), [&word](TextDocument::Lines lines) {
                return forLines(word, lines);
            });
            return each.join(u',');
        });
        break;
    }
    return arguments;
}

// The tool's arguments, the ranges' before a last "-" (stdin) or at the end, then the language's.
QStringList argumentsOf(const Tool &tool, const Language &language, const QStringList &range)
{
    QStringList arguments{words(tool.arguments)};
    const bool stdinLast{!arguments.isEmpty() && arguments.last() == u"-"_s};
    for (const QString &argument : range) {
        arguments.insert(stdinLast ? arguments.size() - 1 : arguments.size(), argument);
    }
    return arguments + words(language.extra);
}

// The search path, then the system's folders (a formatter's script uses their tools).
QString commandPath(QStringList folders)
{
    for (const QString &folder : {u"/usr/bin"_s, u"/bin"_s, u"/usr/sbin"_s, u"/sbin"_s}) {
        if (!folders.contains(folder)) {
            folders.append(folder);
        }
    }
    return folders.join(u':');
}

// A command typed by the user: its program (a path, '~' for the home
// folder, or a name looked for in `folders`) and arguments, split as a shell
// would; the program empty when not found.
QStringList commandLine(const QString &command, const QStringList &folders)
{
    QStringList arguments{QProcess::splitCommand(command)};
    if (arguments.isEmpty()) {
        return {};
    }
    QString &program{arguments.first()};
    if (program.startsWith(u'~')) {
        program = QDir::homePath() + program.sliced(1);
    }
    program = program.contains(u'/') ? (QFileInfo{program}.isExecutable() ? program : QString{})
                                     : QStandardPaths::findExecutable(program, folders);
    return arguments;
}

} // namespace

Formatters::Formatters(lsp::LanguageServers &servers, QObject *parent) : QObject(parent), m_servers{&servers}
{
    // The servers' search path changes with Settings and once the login shell tells its PATH.
    connect(&servers, &lsp::LanguageServers::serversChanged, this, &Formatters::detect);
    detect();
}

Formatters::~Formatters() = default;

QStringList Formatters::folders() const
{
    QStringList folders{m_servers->searchPath()};
    std::ranges::copy(extraFolders, std::back_inserter(folders));
    return folders;
}

void Formatters::detect()
{
    const QStringList searched{folders()};
    m_found.clear();
    m_tools.clear();
    for (const Tool &tool : toolTable) {
        const QString path{QStandardPaths::findExecutable(QString{tool.name}, searched)};
        if (!path.isEmpty()) {
            m_found.insert(QString{tool.name}, path);
        }
        m_tools.append(QVariantMap{
            {u"name"_s, QString{tool.name}},
            {u"languages"_s, QString{tool.languages}},
            {u"path"_s, path},
            {u"install"_s, QString{tool.install}},
            {u"note"_s, QString{tool.note}},
        });
    }
    m_customFound.clear();
    m_syntaxes.clear();
    for (const QVariant &item : std::as_const(m_customFormatters)) {
        QVariantMap custom{item.toMap()};
        const QStringList line{commandLine(custom.value(u"command"_s).toString(), searched)};
        const QString path{line.isEmpty() ? QString{} : line.first()};
        custom.insert(u"path"_s, path);
        m_customFound.append(custom);
        if (!path.isEmpty()) {
            m_syntaxes.append(custom.value(u"syntax"_s).toString());
        }
    }
    for (const Language &language : languages) {
        const QStringList names{words(language.tools)};
        if (std::ranges::any_of(names, [this](const QString &name) { return m_found.contains(name); })) {
            m_syntaxes.append(QString{language.syntax});
        }
    }
    m_syntaxes.removeDuplicates();
    emit toolsChanged();
}

void Formatters::setCustomFormatters(const QVariantList &formatters)
{
    if (formatters == m_customFormatters) {
        return;
    }
    m_customFormatters = formatters;
    emit customFormattersChanged();
    detect();
}

void Formatters::copyInstallCommand(qint32 index)
{
    if (index >= 0 && index < static_cast<qint32>(toolTable.size())) {
        QGuiApplication::clipboard()->setText(QString{toolTable.at(static_cast<std::size_t>(index)).install});
    }
}

bool Formatters::format(Document *document, qint64 start, qint64 end)
{
    if (document == nullptr || document->loading()) {
        return false;
    }
    QList<TextDocument::Lines> ranges;
    if (start != end) {
        const TextBuffer &buffer{document->textDocument()->buffer()};
        const qsizetype from{std::min(start, end)};
        // A selection ending at a line's start does not take that line.
        const qsizetype to{std::max(from, std::max(start, end) - 1)};
        ranges.append({.first = buffer.lineAt(from), .last = buffer.lineAt(to)});
    }
    return formatLines(*document, ranges);
}

bool Formatters::formatEdited(Document *document)
{
    if (document == nullptr || document->loading() || document->textDocument()->editedLines().isEmpty()) {
        return false;
    }
    return formatLines(*document, document->textDocument()->editedLines());
}

bool Formatters::formatLines(Document &document, const QList<TextDocument::Lines> &ranges)
{
    // One at a time per document: a second request while one runs is that one.
    if (std::ranges::any_of(m_running, [&document](const auto &running) { return running->document() == &document; })) {
        return true;
    }
    // A host's documents: by their server only, for now.
    const QUrl url{document.fileUrl()};
    if (url.isEmpty() || url.isLocalFile()) {
        if (std::optional<Run> run{custom(document)}) {
            startRun(document, std::move(*run));
            return true;
        }
        if (std::optional<Run> run{fromTable(document, ranges)}) {
            startRun(document, std::move(*run));
            return true;
        }
    }
    return byServer(document, ranges);
}

bool Formatters::prepareSave(Document *document, qint32 mode)
{
    const bool started{mode == EditedLines ? formatEdited(document) : mode == WholeDocument && format(document, 0, 0)};
    if (!started) {
        return false;
    }
    const quint64 ticket{++m_lastSave};
    m_saving.insert(document, ticket);
    // Not waited for longer: saved as it is, the formatter stopped.
    QTimer::singleShot(saveWaitMs, this, [this, target = QPointer<Document>{document}, ticket]() {
        if (target == nullptr || m_saving.value(target.data()) != ticket) {
            return;
        }
        std::erase_if(m_running, [&target](const auto &running) { return running->document() == target.data(); });
        readyToSave(target.data());
    });
    return true;
}

void Formatters::readyToSave(Document *document)
{
    if (m_saving.remove(document)) {
        emit savable(document);
    }
}

Formatters::Run Formatters::runIn(const Document &document, QString name, QString program, QStringList arguments) const
{
    const QString file{document.fileUrl().toLocalFile()};
    const QString folder{file.isEmpty() ? QString{} : QFileInfo{file}.absolutePath()};
    const bool temp{arguments.contains(u"{temp}"_s)};
    return Run{
        .name = std::move(name),
        .command =
            Command{
                .program = std::move(program),
                .arguments = std::move(arguments),
                .workingDirectory = folder.isEmpty() ? QDir::homePath() : folder,
                .path = commandPath(m_servers->searchPath()),
                .tempName = temp ? (file.isEmpty() ? u"Untitled"_s : QFileInfo{file}.fileName()) : QString{},
            },
    };
}

std::optional<Formatters::Run> Formatters::custom(Document &document) const
{
    const QString syntax{document.textDocument()->syntax()};
    const auto found{std::ranges::find_if(m_customFormatters, [&syntax](const QVariant &item) {
        return item.toMap().value(u"syntax"_s).toString() == syntax;
    })};
    if (found == m_customFormatters.cend()) {
        return std::nullopt;
    }
    const QString command{found->toMap().value(u"command"_s).toString()};
    QStringList line{commandLine(command, folders())};
    const QString typed{QProcess::splitCommand(command).value(0)};
    const QString program{line.isEmpty() ? QString{} : line.takeFirst()};
    const QString file{document.fileUrl().toLocalFile()};
    // Not found: run as typed, to fail saying so.
    return runIn(
        document,
        QFileInfo{typed}.fileName(),
        program.isEmpty() ? typed : program,
        resolve(line, Values{.file = file, .config = {}, .edition = {}})
    );
}

std::optional<Formatters::Run> Formatters::fromTable(Document &document, const QList<TextDocument::Lines> &ranges) const
{
    const Language *const language{languageFor(document.textDocument()->syntax())};
    const QString file{document.fileUrl().toLocalFile()};
    const QString folder{file.isEmpty() ? QString{} : QFileInfo{file}.absolutePath()};
    const Tool *const tool{language != nullptr ? choose(*language, m_found, folder) : nullptr};
    if (tool == nullptr) {
        return std::nullopt;
    }
    const std::optional<Found> config{nearestConfig(folder, tool->configs)};
    const Values values{
        .file = file,
        .config = config ? config->path : QString{},
        .edition = tool->name == "rustfmt"_L1 ? cargoEdition(folder) : QString{},
    };
    return runIn(
        document,
        QString{tool->name},
        m_found.value(QString{tool->name}),
        resolve(argumentsOf(*tool, *language, rangeArguments(*tool, ranges)), values)
    );
}

void Formatters::startRun(Document &document, Run run)
{
    const auto &formatter{m_running.emplace_back(std::make_unique<Formatter>(document, std::move(run.command)))};
    const Formatter *const started{formatter.get()};
    const QPointer<Document> target{&document};
    connect(
        formatter.get(),
        &Formatter::finished,
        this,
        [this, started, target, name = run.name](const QString &error) {
            remove(started);
            finish(target.data(), name, error);
        }
    );
}

bool Formatters::byServer(Document &document, const QList<TextDocument::Lines> &ranges)
{
    // One range to a server: their span.
    const TextBuffer &buffer{document.textDocument()->buffer()};
    const qsizetype start{ranges.isEmpty() ? 0 : buffer.lineStart(ranges.first().first)};
    const qsizetype end{
        ranges.isEmpty() ? 0 : buffer.lineStart(ranges.last().last) + buffer.lineLength(ranges.last().last)
    };
    const QPointer<Document> target{&document};
    return m_servers->format(&document, start, end, [this, target](const QString &error) {
        if (target != nullptr) {
            finish(target.data(), target->textDocument()->languageServer(), error);
        }
    });
}

void Formatters::finish(Document *document, const QString &name, const QString &error)
{
    if (document == nullptr) {
        return;
    }
    if (error.isEmpty()) {
        emit formatted(document);
    } else {
        emit formatFailed(document, tr("%1: %2").arg(name, error));
    }
    readyToSave(document);
}

void Formatters::remove(const Formatter *formatter)
{
    const auto found{std::ranges::find_if(m_running, [formatter](const auto &running) {
        return running.get() == formatter;
    })};
    if (found == m_running.end()) {
        return;
    }
    // Deleted once out of its own signal.
    found->release()->deleteLater();
    m_running.erase(found);
}

} // namespace kode::format
