#include "Formatters.h"

#include "Document.h"
#include "Formatter.h"
#include "LanguageServers.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QStandardPaths>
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
    QString first;
    QString last;
};

QStringList resolve(const QStringList &arguments, const Values &values)
{
    const std::array<std::pair<QString, const QString *>, 5> placeholders{{
        {u"{file}"_s, &values.file},
        {u"{config}"_s, &values.config},
        {u"{edition}"_s, &values.edition},
        {u"{first}"_s, &values.first},
        {u"{last}"_s, &values.last},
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

// The tool's arguments, a range's before a last "-" (stdin) or at the end, then the language's.
QStringList argumentsOf(const Tool &tool, const Language &language, bool ranged)
{
    QStringList arguments{words(tool.arguments)};
    if (ranged) {
        const bool stdinLast{!arguments.isEmpty() && arguments.last() == u"-"_s};
        const QStringList range{words(tool.range)};
        for (const QString &argument : range) {
            arguments.insert(stdinLast ? arguments.size() - 1 : arguments.size(), argument);
        }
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

} // namespace

Formatters::Formatters(const lsp::LanguageServers &servers, QObject *parent) : QObject(parent), m_servers{&servers}
{
    // The servers' search path changes with Settings and once the login shell tells its PATH.
    connect(&servers, &lsp::LanguageServers::serversChanged, this, &Formatters::detect);
    detect();
}

Formatters::~Formatters() = default;

void Formatters::detect()
{
    QStringList folders{m_servers->searchPath()};
    std::ranges::copy(extraFolders, std::back_inserter(folders));
    m_found.clear();
    m_tools.clear();
    for (const Tool &tool : toolTable) {
        const QString path{QStandardPaths::findExecutable(QString{tool.name}, folders)};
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
    m_syntaxes.clear();
    for (const Language &language : languages) {
        const QStringList names{words(language.tools)};
        if (std::ranges::any_of(names, [this](const QString &name) { return m_found.contains(name); })) {
            m_syntaxes.append(QString{language.syntax});
        }
    }
    emit toolsChanged();
}

void Formatters::copyInstallCommand(qint32 index)
{
    if (index >= 0 && index < static_cast<qint32>(toolTable.size())) {
        QGuiApplication::clipboard()->setText(QString{toolTable.at(static_cast<std::size_t>(index)).install});
    }
}

bool Formatters::format(Document *document, qint64 start, qint64 end)
{
    if (document == nullptr || document->loading() ||
        !(document->fileUrl().isEmpty() || document->fileUrl().isLocalFile())) {
        return false;
    }
    const Language *const language{languageFor(document->textDocument()->syntax())};
    const QString file{document->fileUrl().toLocalFile()};
    const QString folder{file.isEmpty() ? QString{} : QFileInfo{file}.absolutePath()};
    const Tool *const tool{language != nullptr ? choose(*language, m_found, folder) : nullptr};
    if (tool == nullptr) {
        return false;
    }
    // One at a time per document: a second request while one runs is that one.
    if (std::ranges::any_of(m_running, [document](const auto &running) { return running->document() == document; })) {
        return true;
    }
    const bool ranged{start != end && !tool->range.isEmpty()};
    const TextBuffer &buffer{document->textDocument()->buffer()};
    const qsizetype from{std::min(start, end)};
    // A selection ending at a line's start does not take that line.
    const qsizetype to{std::max(from, std::max(start, end) - 1)};
    const std::optional<Found> config{nearestConfig(folder, tool->configs)};
    const Values values{
        .file = file,
        .config = config ? config->path : QString{},
        .edition = tool->name == "rustfmt"_L1 ? cargoEdition(folder) : QString{},
        .first = ranged ? QString::number(buffer.lineAt(from) + 1) : QString{},
        .last = ranged ? QString::number(buffer.lineAt(to) + 1) : QString{},
    };
    const QStringList arguments{resolve(argumentsOf(*tool, *language, ranged), values)};
    Command command{
        .program = m_found.value(QString{tool->name}),
        .arguments = arguments,
        .workingDirectory = folder.isEmpty() ? QDir::homePath() : folder,
        .path = commandPath(m_servers->searchPath()),
        .tempName =
            arguments.contains(u"{temp}"_s) ? (file.isEmpty() ? u"Untitled"_s : QFileInfo{file}.fileName()) : QString{},
    };
    const auto &formatter{m_running.emplace_back(std::make_unique<Formatter>(*document, std::move(command)))};
    const Formatter *const started{formatter.get()};
    const QPointer<Document> target{document};
    connect(
        formatter.get(),
        &Formatter::finished,
        this,
        [this, started, target, name = QString{tool->name}](const QString &error) {
            remove(started);
            if (target == nullptr) {
                return;
            }
            if (error.isEmpty()) {
                emit formatted(target.data());
            } else {
                emit formatFailed(target.data(), tr("%1: %2").arg(name, error));
            }
        }
    );
    return true;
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
