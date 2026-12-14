#include "LanguageServers.h"

#include "remote/Files.h"
#include "remote/Hosts.h"
#include "remote/Ssh.h"

#include "Document.h"
#include "HostInstall.h"
#include "LanguageServer.h"
#include "SemanticTokens.h"
#include "TextBuffer.h"
#include "TextDocument.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <optional>
#include <span>

namespace kode::lsp
{

using namespace Qt::StringLiterals;

namespace
{

// A Quick Fix's action of Kode's own: the linter's fix, its changes here.
const QString lintChangesKey{u"kode.lintChanges"_s};

// The linter's fixes for problems on lines [first, last] (not those the server reports too).
QJsonArray lintActions(const TextDocument &text, qsizetype first, qsizetype last)
{
    const TextBuffer &buffer{text.buffer()};
    QJsonArray actions;
    for (const TextDocument::Diagnostic &diagnostic : text.lintDiagnostics()) {
        const bool served{std::ranges::any_of(text.serverDiagnostics(), [&diagnostic](const auto &other) {
            return other.start == diagnostic.start && other.end == diagnostic.end && other.code == diagnostic.code;
        })};
        if (served || diagnostic.fixes.isEmpty() || buffer.lineAt(diagnostic.start) > last ||
            buffer.lineAt(diagnostic.end) < first) {
            continue;
        }
        const TextDocument::Fix &fix{diagnostic.fixes.first()};
        QJsonArray changes;
        for (const TextDocument::Change &change : fix.changes) {
            changes.append(QJsonObject{
                {u"position"_s, change.range.position},
                {u"count"_s, change.range.count},
                {u"text"_s, change.text},
            });
        }
        actions.append(QJsonObject{{u"title"_s, fix.title}, {lintChangesKey, changes}});
    }
    return actions;
}

void applyLintFix(TextDocument &text, const QJsonArray &changes)
{
    QList<TextDocument::Change> edits;
    for (const auto &change : changes) {
        edits.append({
            .range = {.position = change[u"position"_s].toInteger(), .count = change[u"count"_s].toInteger()},
            .text = change[u"text"_s].toString(),
        });
    }
    std::ranges::sort(edits, {}, [](const TextDocument::Change &edit) { return edit.range.position; });
    text.replaceEach(edits, text.place().caret);
}

// A way to start a server: a program looked for in the search path, and its
// arguments, space separated.
struct Candidate {
    QLatin1StringView program;
    QLatin1StringView arguments;
};

constexpr std::array clang{Candidate{.program = "clangd"_L1, .arguments = {}}};
constexpr std::array python{
    Candidate{.program = "basedpyright-langserver"_L1, .arguments = "--stdio"_L1},
    Candidate{.program = "pyright-langserver"_L1, .arguments = "--stdio"_L1},
    Candidate{.program = "pylsp"_L1, .arguments = {}},
};
constexpr std::array rust{Candidate{.program = "rust-analyzer"_L1, .arguments = {}}};
constexpr std::array go{Candidate{.program = "gopls"_L1, .arguments = {}}};
constexpr std::array typescript{Candidate{.program = "typescript-language-server"_L1, .arguments = "--stdio"_L1}};
constexpr std::array qml{Candidate{.program = "qmlls"_L1, .arguments = {}}};
constexpr std::array swift{Candidate{.program = "sourcekit-lsp"_L1, .arguments = {}}};
constexpr std::array shell{Candidate{.program = "bash-language-server"_L1, .arguments = "start"_L1}};
constexpr std::array lua{Candidate{.program = "lua-language-server"_L1, .arguments = {}}};
// jdtls keeps a workspace per project in the user's caches by itself.
constexpr std::array java{Candidate{.program = "jdtls"_L1, .arguments = {}}};
// JetBrains' first, then the community's.
constexpr std::array kotlin{
    Candidate{.program = "kotlin-lsp"_L1, .arguments = "--stdio"_L1},
    Candidate{.program = "kotlin-language-server"_L1, .arguments = {}},
};
constexpr std::array yaml{Candidate{.program = "yaml-language-server"_L1, .arguments = "--stdio"_L1}};
constexpr std::array json{Candidate{.program = "vscode-json-language-server"_L1, .arguments = "--stdio"_L1}};
constexpr std::array html{Candidate{.program = "vscode-html-language-server"_L1, .arguments = "--stdio"_L1}};
constexpr std::array css{Candidate{.program = "vscode-css-language-server"_L1, .arguments = "--stdio"_L1}};
constexpr std::array markdown{Candidate{.program = "marksman"_L1, .arguments = "server"_L1}};
constexpr std::array cmake{Candidate{.program = "neocmakelsp"_L1, .arguments = "stdio"_L1}};
constexpr std::array dockerfile{Candidate{.program = "docker-langserver"_L1, .arguments = "--stdio"_L1}};
constexpr std::array terraform{Candidate{.program = "terraform-ls"_L1, .arguments = "serve"_L1}};
constexpr std::array toml{Candidate{.program = "taplo"_L1, .arguments = "lsp stdio"_L1}};

// A highlighting definition's language, by the protocol's id, and its servers.
struct Language {
    QLatin1StringView syntax;
    QLatin1StringView id;
    std::span<const Candidate> servers;
};

constexpr std::array languages{
    Language{.syntax = "C"_L1, .id = "c"_L1, .servers = clang},
    Language{.syntax = "C++"_L1, .id = "cpp"_L1, .servers = clang},
    Language{.syntax = "ISO C++"_L1, .id = "cpp"_L1, .servers = clang},
    Language{.syntax = "Objective-C"_L1, .id = "objective-c"_L1, .servers = clang},
    Language{.syntax = "Objective-C++"_L1, .id = "objective-cpp"_L1, .servers = clang},
    Language{.syntax = "Python"_L1, .id = "python"_L1, .servers = python},
    Language{.syntax = "Rust"_L1, .id = "rust"_L1, .servers = rust},
    Language{.syntax = "Go"_L1, .id = "go"_L1, .servers = go},
    Language{.syntax = "JavaScript"_L1, .id = "javascript"_L1, .servers = typescript},
    Language{.syntax = "TypeScript"_L1, .id = "typescript"_L1, .servers = typescript},
    Language{.syntax = "QML"_L1, .id = "qml"_L1, .servers = qml},
    Language{.syntax = "Swift"_L1, .id = "swift"_L1, .servers = swift},
    Language{.syntax = "Bash"_L1, .id = "shellscript"_L1, .servers = shell},
    Language{.syntax = "Zsh"_L1, .id = "shellscript"_L1, .servers = shell},
    Language{.syntax = "Lua"_L1, .id = "lua"_L1, .servers = lua},
    Language{.syntax = "Java"_L1, .id = "java"_L1, .servers = java},
    Language{.syntax = "Kotlin"_L1, .id = "kotlin"_L1, .servers = kotlin},
    Language{.syntax = "YAML"_L1, .id = "yaml"_L1, .servers = yaml},
    Language{.syntax = "JSON"_L1, .id = "json"_L1, .servers = json},
    // KSyntaxHighlighting's generated JSON with comments, which takes *.json too.
    Language{.syntax = "JSONC"_L1, .id = "jsonc"_L1, .servers = json},
    Language{.syntax = "HTML"_L1, .id = "html"_L1, .servers = html},
    Language{.syntax = "CSS"_L1, .id = "css"_L1, .servers = css},
    Language{.syntax = "Markdown"_L1, .id = "markdown"_L1, .servers = markdown},
    Language{.syntax = "CMake"_L1, .id = "cmake"_L1, .servers = cmake},
    Language{.syntax = "Dockerfile"_L1, .id = "dockerfile"_L1, .servers = dockerfile},
    Language{.syntax = "Terraform"_L1, .id = "terraform"_L1, .servers = terraform},
    Language{.syntax = "TOML"_L1, .id = "toml"_L1, .servers = toml},
};

// The languages' names in Settings, by their servers, and how to install one:
// on this Mac (Homebrew), and on a Linux host by its distribution (HostInstall).
struct ServerGroup {
    QLatin1StringView languages;
    std::span<const Candidate> servers;
    QLatin1StringView install;
    LinuxPackages linux;
};

constexpr std::array serverGroups{
    ServerGroup{
        .languages = "C, C++, Objective-C"_L1,
        .servers = clang,
        .install = "brew install llvm"_L1,
        .linux =
            LinuxPackages{
                .debian = "clangd"_L1,
                .fedora = "clang-tools-extra"_L1,
                .arch = "clang"_L1,
                .suse = "clang-tools"_L1,
                .alpine = "clang-extra-tools"_L1
            },
    },
    ServerGroup{
        .languages = "Python"_L1,
        .servers = python,
        .install = "brew install basedpyright"_L1,
        .linux =
            LinuxPackages{
                .debian = "python3-pylsp"_L1,
                .fedora = "python3-lsp-server"_L1,
                .arch = "python-lsp-server"_L1,
                .suse = "python3-python-lsp-server"_L1,
                .alpine = "py3-lsp-server"_L1,
                .any = "pipx install basedpyright"_L1
            },
    },
    ServerGroup{
        .languages = "Rust"_L1,
        .servers = rust,
        .install = "brew install rust-analyzer"_L1,
        .linux =
            LinuxPackages{
                .fedora = "rust-analyzer"_L1,
                .arch = "rust-analyzer"_L1,
                .alpine = "rust-analyzer"_L1,
                .any = "rustup component add rust-analyzer"_L1
            },
    },
    ServerGroup{
        .languages = "Go"_L1,
        .servers = go,
        .install = "brew install gopls"_L1,
        .linux =
            LinuxPackages{
                .debian = "gopls"_L1,
                .fedora = "golang-x-tools-gopls"_L1,
                .arch = "gopls"_L1,
                .alpine = "gopls"_L1,
                .any = "go install golang.org/x/tools/gopls@latest"_L1
            },
    },
    ServerGroup{
        .languages = "JavaScript, TypeScript"_L1,
        .servers = typescript,
        .install = "brew install typescript-language-server"_L1,
        .linux =
            LinuxPackages{
                .arch = "typescript-language-server"_L1,
                .any = "npm install -g typescript-language-server typescript"_L1
            },
    },
    ServerGroup{
        .languages = "QML"_L1,
        .servers = qml,
        .install = "brew install qt"_L1,
        .linux =
            LinuxPackages{
                .debian = "qt6-declarative-dev-tools qt6-declarative-dev"_L1,
                .fedora = "qt6-qtdeclarative-devel"_L1,
                .arch = "qt6-declarative"_L1,
                .alpine = "qt6-qtdeclarative-dev"_L1,
                .any = "# qmlls comes with Qt 6 (the Qt installer's <version>/gcc_64/bin): add that folder above"_L1
            },
    },
    // Comes with Xcode's command-line tools.
    ServerGroup{
        .languages = "Swift"_L1,
        .servers = swift,
        .install = "xcode-select --install"_L1,
        .linux = LinuxPackages{.any = "# sourcekit-lsp comes with Swift: https://www.swift.org/install/linux/"_L1},
    },
    ServerGroup{
        .languages = "Bash, Zsh"_L1,
        .servers = shell,
        .install = "brew install bash-language-server"_L1,
        .linux = LinuxPackages{.arch = "bash-language-server"_L1, .any = "npm install -g bash-language-server"_L1},
    },
    ServerGroup{
        .languages = "Lua"_L1,
        .servers = lua,
        .install = "brew install lua-language-server"_L1,
        .linux =
            LinuxPackages{
                .arch = "lua-language-server"_L1,
                .alpine = "lua-language-server"_L1,
                .any = "# lua-language-server: https://github.com/LuaLS/lua-language-server/releases"_L1
            },
    },
    ServerGroup{
        .languages = "Java"_L1,
        .servers = java,
        .install = "brew install jdtls"_L1,
        .linux = LinuxPackages{.any = "# jdtls: https://download.eclipse.org/jdtls/milestones/"_L1},
    },
    ServerGroup{
        .languages = "Kotlin"_L1,
        .servers = kotlin,
        .install = "brew install --cask kotlin-lsp"_L1,
        .linux = LinuxPackages{.any = "# kotlin-lsp: https://github.com/Kotlin/kotlin-lsp/releases"_L1},
    },
    ServerGroup{
        .languages = "YAML"_L1,
        .servers = yaml,
        .install = "brew install yaml-language-server"_L1,
        .linux = LinuxPackages{.arch = "yaml-language-server"_L1, .any = "npm install -g yaml-language-server"_L1},
    },
    ServerGroup{
        .languages = "JSON"_L1,
        .servers = json,
        .install = "brew install vscode-langservers-extracted"_L1,
        .linux = LinuxPackages{.any = "npm install -g vscode-langservers-extracted"_L1},
    },
    ServerGroup{
        .languages = "HTML"_L1,
        .servers = html,
        .install = "brew install vscode-langservers-extracted"_L1,
        .linux = LinuxPackages{.any = "npm install -g vscode-langservers-extracted"_L1},
    },
    ServerGroup{
        .languages = "CSS"_L1,
        .servers = css,
        .install = "brew install vscode-langservers-extracted"_L1,
        .linux = LinuxPackages{.any = "npm install -g vscode-langservers-extracted"_L1},
    },
    ServerGroup{
        .languages = "Markdown"_L1,
        .servers = markdown,
        .install = "brew install marksman"_L1,
        .linux =
            LinuxPackages{
                .any =
                    "mkdir -p ~/.local/bin && curl -fsSL -o ~/.local/bin/marksman https://github.com/artempyanykh/marksman/releases/latest/download/marksman-linux-{arch} && chmod +x ~/.local/bin/marksman"_L1
            },
    },
    ServerGroup{
        .languages = "CMake"_L1,
        .servers = cmake,
        .install = "brew install neocmakelsp"_L1,
        .linux = LinuxPackages{.any = "cargo install neocmakelsp"_L1},
    },
    ServerGroup{
        .languages = "Dockerfile"_L1,
        .servers = dockerfile,
        .install = "brew install dockerfile-language-server"_L1,
        .linux = LinuxPackages{.any = "npm install -g dockerfile-language-server-nodejs"_L1},
    },
    ServerGroup{
        .languages = "Terraform"_L1,
        .servers = terraform,
        .install = "brew install terraform-ls"_L1,
        .linux = LinuxPackages{.any = "go install github.com/hashicorp/terraform-ls@latest"_L1},
    },
    ServerGroup{
        .languages = "TOML"_L1,
        .servers = toml,
        .install = "brew install taplo"_L1,
        .linux =
            LinuxPackages{.arch = "taplo-cli"_L1, .alpine = "taplo"_L1, .any = "cargo install taplo-cli --locked"_L1},
    },
};

// The programs a group (or groups) looks for, each once.
QStringList programNames(std::span<const ServerGroup> groups)
{
    QStringList names;
    for (const ServerGroup &group : groups) {
        std::ranges::for_each(group.servers, [&names](const Candidate &candidate) {
            if (!names.contains(QString{candidate.program})) {
                names.append(QString{candidate.program});
            }
        });
    }
    return names;
}

// C and the like: a header and its source.
constexpr std::array headerSuffixes{"h"_L1, "hh"_L1, "hpp"_L1, "hxx"_L1, "h++"_L1};
constexpr std::array sourceSuffixes{"c"_L1, "cc"_L1, "cpp"_L1, "cxx"_L1, "c++"_L1, "m"_L1, "mm"_L1};

// Larger texts are not sent: each would go whole to the server when opened.
constexpr qsizetype maxLength{qsizetype{8} * 1024 * 1024};
// How long the login shell may take to tell its PATH.
constexpr qint32 shellTimeoutMs{5000};
constexpr QLatin1StringView pathMarker{"__KODE_PATH__"};

const Language *languageFor(const QString &syntax)
{
    const auto found{std::ranges::find(languages, syntax, &Language::syntax)};
    return found != languages.cend() ? &*found : nullptr;
}

struct Program {
    QString path;
    QStringList arguments;
};

std::optional<Program> findProgram(std::span<const Candidate> candidates, const QStringList &folders)
{
    for (const Candidate &candidate : candidates) {
        const QString name{candidate.program};
        const QString path{QStandardPaths::findExecutable(name, folders)};
        if (!path.isEmpty()) {
            return Program{.path = path, .arguments = QString{candidate.arguments}.split(u' ', Qt::SkipEmptyParts)};
        }
    }
    return std::nullopt;
}

// A command typed by the user: its program (a path, '~' for the home
// folder, or a name looked for in `folders`) and arguments, split as a shell would.
std::optional<Program> findCommand(const QString &command, const QStringList &folders)
{
    QStringList arguments{QProcess::splitCommand(command)};
    if (arguments.isEmpty()) {
        return std::nullopt;
    }
    QString program{arguments.takeFirst()};
    if (program.startsWith(u'~')) {
        program = QDir::homePath() + program.sliced(1);
    }
    const QString path{
        program.contains(u'/') ? (QFileInfo{program}.isExecutable() ? program : QString{})
                               : QStandardPaths::findExecutable(program, folders)
    };
    if (path.isEmpty()) {
        return std::nullopt;
    }
    return Program{.path = path, .arguments = arguments};
}

bool isClangd(const QString &program)
{
    return QFileInfo{program}.fileName() == u"clangd"_s;
}

// VS Code's JSON, HTML and CSS servers format only when asked to.
QJsonObject formatterOptions(const QString &program)
{
    const QString name{QFileInfo{program}.fileName()};
    if (!name.startsWith(u"vscode-"_s) || !name.endsWith(u"-language-server"_s)) {
        return {};
    }
    return {{u"provideFormatter"_s, true}};
}

// The other file of a header and its source, beside it; empty: none.
QString counterpart(const QString &file)
{
    const QFileInfo info{file};
    const QString suffix{info.suffix().toLower()};
    const bool header{std::ranges::contains(headerSuffixes, suffix)};
    if (!header && !std::ranges::contains(sourceSuffixes, suffix)) {
        return {};
    }
    const QString base{info.path() + u'/' + info.completeBaseName() + u'.'};
    for (const QLatin1StringView other : header ? std::span<const QLatin1StringView>{sourceSuffixes}
                                                : std::span<const QLatin1StringView>{headerSuffixes}) {
        if (const QString candidate{base + other}; QFileInfo::exists(candidate)) {
            return candidate;
        }
    }
    return {};
}

// A server's file:// URI as Kode names it: the same, or on the server's host.
QUrl kodeUrl(const QString &destination, const QUrl &uri)
{
    if (destination.isEmpty() || uri.scheme() != u"file"_s) {
        return uri;
    }
    return remote::ssh::fileUrl(destination, uri.path());
}

// A Location or LocationLink: where it points.
QVariantMap location(const QJsonValue &value, const QString &destination)
{
    const bool link{value[u"targetUri"_s].isString()};
    const QUrl file{kodeUrl(destination, QUrl{value[link ? u"targetUri"_s : u"uri"_s].toString()})};
    const QJsonValue range{value[link ? u"targetSelectionRange"_s : u"range"_s]};
    const QJsonValue start{range[u"start"_s]};
    const QJsonValue end{range[u"end"_s]};
    const qint64 line{start[u"line"_s].toInteger()};
    const qint64 column{start[u"character"_s].toInteger()};
    return {
        {u"file"_s, file},
        {u"line"_s, line},
        {u"column"_s, column},
        // On one line: its characters; else none.
        {u"length"_s, end[u"line"_s].toInteger() == line ? end[u"character"_s].toInteger() - column : 0},
        {u"label"_s, u"%1:%2"_s.arg(file.fileName()).arg(line + 1)},
    };
}

// textDocument/definition's result: none, one or a list.
QVariantList locations(const QJsonValue &result, const QString &destination)
{
    QVariantList list;
    if (result.isObject()) {
        list.append(location(result, destination));
    }
    // Parentheses: braces would make a list holding the array.
    const QJsonArray items(result.toArray());
    std::ranges::transform(items, std::back_inserter(list), [&destination](const QJsonValue &item) {
        return location(item, destination);
    });
    return list;
}

// The folders above `path` on a host, deepest first, each with ".git".
QStringList gitsAbove(const QString &path)
{
    QStringList gits;
    for (qsizetype slash{path.lastIndexOf(u'/')}; slash > 0; slash = path.lastIndexOf(u'/', slash - 1)) {
        gits.append(path.left(slash) + u"/.git"_s);
    }
    gits.append(u"/.git"_s);
    return gits;
}

// The nearest folder above `file` with a .git, else the file's.
QUrl rootFor(const QString &file)
{
    const QString folder{QFileInfo{file}.absolutePath()};
    QDir dir{folder};
    while (!dir.exists(u".git"_s)) {
        if (!dir.cdUp()) {
            return QUrl::fromLocalFile(folder);
        }
    }
    return QUrl::fromLocalFile(dir.absolutePath());
}

// The folder of the compilation database clangd would not find itself: it
// looks in the root and in build/, not in a build folder of each
// configuration (build/Debug, cmake-build-debug…). The newest wins.
// The folder holding the newest `name` among the root's subfolders and build/'s.
QString newestBuildFolder(const QString &root, const QString &name)
{
    QFileInfoList found;
    for (const QString &parent : {root, root + u"/build"_s}) {
        for (const QFileInfo &folder : QDir{parent}.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (const QFileInfo file{folder.filePath() + u'/' + name}; file.isFile()) {
                found.append(file);
            }
        }
    }
    const auto newest{std::ranges::max_element(found, {}, [](const QFileInfo &file) { return file.lastModified(); })};
    return newest != found.cend() ? newest->absolutePath() : QString{};
}

QString compilationDatabase(const QString &root, const QString &chosen)
{
    if (!chosen.isEmpty()) {
        return chosen;
    }
    const QString name{u"compile_commands.json"_s};
    const QDir dir{root};
    if (dir.exists(name) || dir.exists(u"build/"_s + name)) {
        return {};
    }
    return newestBuildFolder(root, name);
}

// qmlls finds the project's own modules in its build folder (CMake's), and
// is kept from running CMake builds itself.
QStringList qmllsArguments(const QString &root, const QString &chosen)
{
    const QString build{
        !chosen.isEmpty()                                      ? chosen
        : QFileInfo::exists(root + u"/build/CMakeCache.txt"_s) ? root + u"/build"_s
                                                               : newestBuildFolder(root, u"CMakeCache.txt"_s)
    };
    QStringList arguments{u"--no-cmake-calls"_s};
    if (!build.isEmpty()) {
        arguments << u"-b"_s << build;
    }
    return arguments;
}

// `folder` and `root` are one project's: the same, or one under the other, on the same machine.
bool related(const QUrl &folder, const QUrl &root)
{
    if (folder.scheme() != root.scheme() || folder.authority() != root.authority()) {
        return false;
    }
    const QString one{folder.path()};
    const QString other{root.path()};
    return one == other || other.startsWith(one + u'/') || one.startsWith(other + u'/');
}

bool readsBuild(const QString &program)
{
    return isClangd(program) || QFileInfo{program}.fileName() == u"qmlls"_s;
}

QJsonObject serverOptions(const Program &program, const QUrl &root, const QString &chosen)
{
    if (!isClangd(program.path)) {
        return formatterOptions(program.path);
    }
    QJsonObject options{{u"clangdFileStatus"_s, true}};
    if (const QString database{compilationDatabase(root.toLocalFile(), chosen)}; !database.isEmpty()) {
        options.insert(u"compilationDatabasePath"_s, database);
    }
    return options;
}

// A code action's changes, when they are all to `uri`'s text; else none.
std::optional<TextDocument::Fix> fixIn(const TextBuffer &buffer, const QUrl &uri, const QJsonValue &action)
{
    const QJsonObject changes{action[u"edit"_s][u"changes"_s].toObject()};
    if (changes.size() != 1 || QUrl{changes.begin().key()} != uri) {
        return std::nullopt;
    }
    // Not braces: they would make an array holding the array.
    const QJsonArray edits = changes.begin().value().toArray();
    TextDocument::Fix fix{.title = action[u"title"_s].toString(), .changes = {}};
    fix.changes.reserve(edits.size());
    std::ranges::transform(edits, std::back_inserter(fix.changes), [&buffer](const QJsonValue &edit) {
        const qsizetype from{positionIn(buffer, edit[u"range"_s][u"start"_s])};
        const qsizetype to{positionIn(buffer, edit[u"range"_s][u"end"_s])};
        return TextDocument::Change{
            .range = {.position = from, .count = std::max(qsizetype{0}, to - from)},
            .text = edit[u"newText"_s].toString(),
        };
    });
    return fix;
}

TextDocument::Diagnostic diagnosticOf(const TextBuffer &buffer, const QUrl &uri, const QJsonValue &item)
{
    const QJsonValue range{item[u"range"_s]};
    // clangd says a fix exists: how to make it.
    QString message{item[u"message"_s].toString()};
    if (message.endsWith(u" (fix available)"_s)) {
        message.insert(message.size() - 1, u": ⌥↩"_s);
    }
    TextDocument::Diagnostic diagnostic{
        .message = message,
        .source = item[u"source"_s].toString(),
        // A string or a number.
        .code = item[u"code"_s].toVariant().toString(),
        .link = item[u"codeDescription"_s][u"href"_s].toString(),
        .fixes = {},
        .start = positionIn(buffer, range[u"start"_s]),
        .end = positionIn(buffer, range[u"end"_s]),
        .severity = item[u"severity"_s].toInteger(TextDocument::Diagnostic::Error),
    };
    for (const auto &action : item[u"codeActions"_s].toArray()) {
        if (std::optional<TextDocument::Fix> fix{fixIn(buffer, uri, action)}) {
            diagnostic.fixes.append(*std::move(fix));
        }
    }
    return diagnostic;
}

QJsonObject protocolPosition(qsizetype line, qsizetype character)
{
    return {{u"line"_s, line}, {u"character"_s, character}};
}

} // namespace

LanguageServers::LanguageServers(QObject *parent) : QObject(parent)
{
    m_bindTimer.setSingleShot(true);
    m_bindTimer.setInterval(0);
    connect(&m_bindTimer, &QTimer::timeout, this, &LanguageServers::bindScheduled);
    // Tokens follow typing a moment later, not at each key.
    constexpr qint32 semanticDelayMs{200};
    m_semanticTimer.setSingleShot(true);
    m_semanticTimer.setInterval(semanticDelayMs);
    connect(&m_semanticTimer, &QTimer::timeout, this, &LanguageServers::semanticScheduled);
    // An interactive login shell, as a terminal starts: PATH is often set in .zshrc.
    m_shell.setProgram(qEnvironmentVariable("SHELL", u"/bin/zsh"_s));
    m_shell.setArguments({u"-ilc"_s, u"printf '\\n%s%s%s' %1 \"$PATH\" %1"_s.arg(pathMarker)});
    m_shell.setStandardInputFile(QProcess::nullDevice());
    m_shell.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_shell, &QProcess::finished, this, &LanguageServers::readShellPath);
    connect(&m_shell, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            readShellPath();
        }
    });
    m_shellTimeout.setSingleShot(true);
    connect(&m_shellTimeout, &QTimer::timeout, &m_shell, &QProcess::kill);
    m_shell.start();
    m_shellTimeout.start(shellTimeoutMs);
}

LanguageServers::~LanguageServers()
{
    // Killed as a member, the shell would end into readShellPath() over members already gone.
    m_shell.disconnect(this);
    m_shell.kill();
    m_shell.waitForFinished();
}

void LanguageServers::readShellPath()
{
    m_shellTimeout.stop();
    const QString output{QString::fromLocal8Bit(m_shell.readAllStandardOutput())};
    const qsizetype start{output.indexOf(pathMarker)};
    const qsizetype end{output.lastIndexOf(pathMarker)};
    QStringList folders{
        start >= 0 && end > start ? output.mid(start + pathMarker.size(), end - start - pathMarker.size()).split(u':')
                                  : qEnvironmentVariable("PATH").split(u':')
    };
    folders.removeAll(QString{});
    m_shellPath = folders.join(u':');
    restart();
    emit shellPathRead();
}

QStringList LanguageServers::searchPath() const
{
    QStringList folders{m_searchFolders};
    for (const QString &folder : m_shellPath.split(u':', Qt::SkipEmptyParts)) {
        if (!folders.contains(folder)) {
            folders.append(folder);
        }
    }
    return folders;
}

QStringList LanguageServers::shellPath() const
{
    return m_shellPath.split(u':', Qt::SkipEmptyParts);
}

void LanguageServers::setEnabled(bool enabled)
{
    if (enabled == this->enabled()) {
        return;
    }
    m_flags = enabled ? (m_flags | Enabled) : (m_flags & ~Enabled);
    emit settingsChanged();
    restart();
}

void LanguageServers::setSearchFolders(const QStringList &folders)
{
    if (folders == m_searchFolders) {
        return;
    }
    m_searchFolders = folders;
    emit settingsChanged();
    restart();
}

void LanguageServers::setHostFolders(const QVariantMap &folders)
{
    if (folders == m_hostFolders) {
        return;
    }
    m_hostFolders = folders;
    emit settingsChanged();
    restart();
}

QStringList LanguageServers::foldersOn(const QString &destination) const
{
    // Then where distributions put Qt's tools (qmlls), off the PATH.
    return m_hostFolders.value(destination).toStringList() +
           QStringList{u"/usr/lib/qt6/bin"_s, u"/usr/lib64/qt6/bin"_s};
}

void LanguageServers::detectOnHost(const QString &destination)
{
    remote::Host *const host{remote::Hosts::shared().host(destination)};
    if (host == nullptr) {
        return;
    }
    const QStringList names{programNames(serverGroups)};
    m_flags |= DetectingOnHost;
    m_hostServersDestination = destination;
    m_hostServers.clear();
    m_hostPath.clear();
    emit hostServersChanged();
    const QPointer<LanguageServers> self{this};
    const QStringList folders{foldersOn(destination)};
    host->whenOnline(this, [self, destination, names, folders](auto connection) {
        if (self == nullptr) {
            return;
        }
        if (!connection) {
            self->hostServersFound(destination, {}, {});
            return;
        }
        connection->get().request(
            u"process/which"_s,
            {{u"names"_s, QJsonArray::fromStringList(names)}, {u"folders"_s, QJsonArray::fromStringList(folders)}},
            [self, destination](const remote::Connection::Result &which) {
                if (self != nullptr) {
                    self->readOsRelease(destination, which ? which->toObject() : QJsonObject{});
                }
            }
        );
    });
}

void LanguageServers::readOsRelease(const QString &destination, const QJsonObject &found)
{
    const remote::Host *const host{remote::Hosts::shared().host(destination)};
    remote::Connection *const connection{host != nullptr ? host->connection() : nullptr};
    if (connection == nullptr || host->os() != u"linux"_s) {
        hostServersFound(destination, found, {});
        return;
    }
    const QPointer<LanguageServers> self{this};
    // Which distribution, for its package manager: a missing file tells nothing.
    remote::files::read(*connection, u"/etc/os-release"_s, [self, destination, found](auto read) {
        if (self != nullptr) {
            self->hostServersFound(destination, found, read ? QByteArrayView{read->bytes} : QByteArrayView{});
        }
    });
}

void LanguageServers::hostServersFound(const QString &destination, const QJsonObject &result, QByteArrayView osRelease)
{
    if (destination != m_hostServersDestination) {
        return;
    }
    m_flags &= ~DetectingOnHost;
    const remote::Host *const host{remote::Hosts::shared().host(destination)};
    const bool mac{host != nullptr && host->os() == u"darwin"_s};
    const QString machine{host != nullptr ? host->arch() : QString{}};
    const Distro distro{distroOf(osRelease)};
    m_hostDistro = mac ? u"macOS (Homebrew)"_s : distroName(distro);
    const QJsonObject found{result.value(u"found"_s).toObject()};
    m_hostServers.clear();
    for (const ServerGroup &group : serverGroups) {
        const QStringList names{programNames(std::span{&group, 1})};
        const auto first{std::ranges::find_if(names, [&found](const QString &name) { return found.contains(name); })};
        m_hostServers.append(QVariantMap{
            {u"languages"_s, QString{group.languages}},
            {u"path"_s, first == names.cend() ? QString{} : found.value(*first).toString()},
            {u"servers"_s, names.join(u", "_s)},
            {u"install"_s, mac ? QString{group.install} : installCommand(group.linux, distro, machine)},
        });
    }
    m_hostPath.clear();
    std::ranges::for_each(result.value(u"path"_s).toArray(), [this](const QJsonValue &folder) {
        m_hostPath.append(folder.toString());
    });
    emit hostServersChanged();
}

void LanguageServers::copyHostInstallCommand(qint32 index) const
{
    if (index >= 0 && index < m_hostServers.size()) {
        QGuiApplication::clipboard()->setText(m_hostServers.at(index).toMap().value(u"install"_s).toString());
    }
}

void LanguageServers::setClangdThreads(qint32 threads)
{
    if (threads == m_clangdThreads) {
        return;
    }
    m_clangdThreads = threads;
    emit settingsChanged();
    restart();
}

void LanguageServers::copyInstallCommand(qint32 index)
{
    if (index >= 0 && index < static_cast<qint32>(serverGroups.size())) {
        QGuiApplication::clipboard()->setText(QString{serverGroups.at(static_cast<std::size_t>(index)).install});
    }
}

void LanguageServers::setCustomServers(const QVariantList &servers)
{
    if (servers == m_customServers) {
        return;
    }
    m_customServers = servers;
    emit settingsChanged();
    restart();
}

void LanguageServers::setPluginServers(const QVariantList &servers)
{
    if (servers == m_pluginServers) {
        return;
    }
    m_pluginServers = servers;
    restart();
}

std::optional<LanguageServers::Choice> LanguageServers::serverFor(const QString &syntax) const
{
    // The user's own first, then the plugins', for the syntax as the status bar shows it.
    for (const QVariantList &list : {std::as_const(m_customServers), std::as_const(m_pluginServers)}) {
        const auto entry{std::ranges::find_if(list, [&syntax](const QVariant &item) {
            return item.toMap().value(u"syntax"_s).toString() == syntax;
        })};
        if (entry != list.cend()) {
            const QVariantMap server{entry->toMap()};
            std::optional<Program> program{findCommand(server.value(u"command"_s).toString(), searchPath())};
            if (!program.has_value()) {
                return std::nullopt;
            }
            const QString id{server.value(u"languageId"_s).toString()};
            return Choice{
                .path = program->path,
                .arguments = program->arguments,
                .languageId = id.isEmpty() ? syntax.toLower() : id,
            };
        }
    }
    const Language *const language{languageFor(syntax)};
    if (language == nullptr) {
        return std::nullopt;
    }
    std::optional<Program> program{findProgram(language->servers, searchPath())};
    if (!program.has_value()) {
        return std::nullopt;
    }
    if (isClangd(program->path)) {
        // Analyzing and indexing in the background, on few threads: less CPU.
        program->arguments << u"-j=%1"_s.arg(m_clangdThreads) << u"--background-index-priority=low"_s;
    }
    return Choice{.path = program->path, .arguments = program->arguments, .languageId = QString{language->id}};
}

void LanguageServers::detect()
{
    if (m_shell.state() != QProcess::NotRunning) {
        return;
    }
    m_shell.start();
    m_shellTimeout.start(shellTimeoutMs);
}

void LanguageServers::restart()
{
    for (Entry &entry : m_entries) {
        unbind(entry);
    }
    m_servers.clear();
    m_found.clear();
    const QStringList folders{searchPath()};
    for (const ServerGroup &group : serverGroups) {
        const std::optional<Program> program{findProgram(group.servers, folders)};
        QStringList names;
        for (const Candidate &candidate : group.servers) {
            if (const QString name{QFileInfo{QString{candidate.program}}.fileName()}; !names.contains(name)) {
                names.append(name);
            }
        }
        m_found.append(QVariantMap{
            {u"languages"_s, QString{group.languages}},
            {u"path"_s, program.has_value() ? program->path : QString{}},
            {u"servers"_s, names.join(u", "_s)},
            {u"install"_s, QString{group.install}},
        });
    }
    m_customFound.clear();
    for (const QVariant &item : std::as_const(m_customServers)) {
        QVariantMap server{item.toMap()};
        const std::optional<Program> program{findCommand(server.value(u"command"_s).toString(), folders)};
        server.insert(u"path"_s, program.has_value() ? program->path : QString{});
        m_customFound.append(server);
    }
    m_pluginFound.clear();
    for (const QVariant &item : std::as_const(m_pluginServers)) {
        QVariantMap server{item.toMap()};
        const std::optional<Program> program{findCommand(server.value(u"command"_s).toString(), folders)};
        server.insert(u"path"_s, program.has_value() ? program->path : QString{});
        m_pluginFound.append(server);
    }
    emit serversChanged();
    if (!enabled() || m_shellPath.isEmpty()) {
        return;
    }
    for (Entry &entry : m_entries) {
        bind(entry);
    }
}

qint32 LanguageServers::findDefinition(const Document *document, qsizetype position)
{
    const auto found{m_entries.constFind(document)};
    if (found == m_entries.cend() || found->server == nullptr || found->document == nullptr) {
        return 0;
    }
    const TextBuffer &buffer{found->document->textDocument()->buffer()};
    const qsizetype line{buffer.lineAt(position)};
    LanguageServer *const server{find(found->server)};
    if (server == nullptr) {
        return 0;
    }
    const qint32 ticket{++m_lastTicket};
    server->request(
        u"textDocument/definition"_s,
        QJsonObject{
            {u"textDocument"_s, QJsonObject{{u"uri"_s, found->uri.toString()}}},
            {u"position"_s, protocolPosition(line, position - buffer.lineStart(line))},
        },
        // A qint64 copy: the lambda keeps no padding.
        [this, wide = qint64{ticket}, destination = server->destination()](const QJsonValue &result) {
            emit locationsFound(static_cast<qint32>(wide), locations(result, destination));
        }
    );
    return ticket;
}

qint32 LanguageServers::findReferences(const Document *document, qsizetype position)
{
    const auto found{m_entries.constFind(document)};
    if (found == m_entries.cend() || found->server == nullptr || found->document == nullptr) {
        return 0;
    }
    const TextBuffer &buffer{found->document->textDocument()->buffer()};
    const qsizetype line{buffer.lineAt(position)};
    LanguageServer *const server{find(found->server)};
    if (server == nullptr) {
        return 0;
    }
    const qint32 ticket{++m_lastTicket};
    server->request(
        u"textDocument/references"_s,
        QJsonObject{
            {u"textDocument"_s, QJsonObject{{u"uri"_s, found->uri.toString()}}},
            {u"position"_s, protocolPosition(line, position - buffer.lineStart(line))},
            {u"context"_s, QJsonObject{{u"includeDeclaration"_s, true}}},
        },
        [this, wide = qint64{ticket}, destination = server->destination()](const QJsonValue &result) {
            emit referencesFound(static_cast<qint32>(wide), locations(result, destination));
        }
    );
    return ticket;
}

qint32 LanguageServers::requestAt(
    const QString &syntax,
    const QString &method,
    const QList<Place> &places,
    const QJsonObject &extra
)
{
    if (!enabled() || m_shellPath.isEmpty() || places.isEmpty() || !places.first().file.isLocalFile()) {
        return 0;
    }
    const std::optional<Choice> choice{serverFor(syntax)};
    if (!choice.has_value()) {
        return 0;
    }
    const QUrl root{rootFor(places.first().file.toLocalFile())};
    const QString chosen{buildFolderFor(root)};
    QString launched;
    // Not looked up yet: here.
    const QStringList launcher{launcherFor(root, choice->path, launched).value_or(QStringList{})};
    Program program{.path = launcher.isEmpty() ? choice->path : launched, .arguments = choice->arguments};
    if (QFileInfo{program.path}.fileName() == u"qmlls"_s && !program.arguments.contains(u"-b"_s)) {
        program.arguments << qmllsArguments(root.toLocalFile(), chosen);
    }
    LanguageServer *const server{
        this->server(program.path, program.arguments, serverOptions(program, root, chosen), root, nullptr, launcher)
    };
    QSet<QUrl> open;
    for (const Entry &entry : std::as_const(m_entries)) {
        if (entry.server == server) {
            open.insert(entry.uri);
        }
    }
    const qint32 ticket{++m_lastTicket};
    Asking asking{.answers = QList<QVariantList>(places.size()), .opened = {}, .server = server, .left = places.size()};
    for (const Place &place : places) {
        if (open.contains(place.file) || asking.opened.contains(place.file)) {
            continue;
        }
        QFile file{place.file.toLocalFile()};
        if (!file.open(QIODevice::ReadOnly) || file.size() > maxLength) {
            continue;
        }
        server->notify(
            u"textDocument/didOpen"_s,
            QJsonObject{
                {u"textDocument"_s,
                 QJsonObject{
                     {u"uri"_s, place.file.toString()},
                     {u"languageId"_s, choice->languageId},
                     {u"version"_s, 1},
                     {u"text"_s, QString::fromUtf8(file.readAll())},
                 }}
            }
        );
        asking.opened.append(place.file);
    }
    m_asking.insert(ticket, std::move(asking));
    for (qsizetype index{0}; index < places.size(); ++index) {
        QJsonObject params{extra};
        params.insert(u"textDocument"_s, QJsonObject{{u"uri"_s, places.at(index).file.toString()}});
        params.insert(u"position"_s, protocolPosition(places.at(index).line, places.at(index).column));
        server->request(
            method,
            params,
            [this, wide = qint64{ticket}, index, destination = server->destination()](const QJsonValue &result) {
                answered(static_cast<qint32>(wide), index, locations(result, destination));
            }
        );
    }
    QTimer::singleShot(std::chrono::seconds{10}, this, [this, wide = qint64{ticket}] {
        finishAsking(static_cast<qint32>(wide));
    });
    return ticket;
}

void LanguageServers::answered(qint32 ticket, qsizetype index, QVariantList found)
{
    const auto asking{m_asking.find(ticket)};
    if (asking == m_asking.end()) {
        return;
    }
    asking->answers[index] = std::move(found);
    if (--asking->left == 0) {
        finishAsking(ticket);
    }
}

void LanguageServers::finishAsking(qint32 ticket)
{
    if (!m_asking.contains(ticket)) {
        return;
    }
    const Asking asking{m_asking.take(ticket)};
    if (LanguageServer *const server{find(asking.server)}; server != nullptr) {
        for (const QUrl &file : asking.opened) {
            server->notify(
                u"textDocument/didClose"_s,
                QJsonObject{{u"textDocument"_s, QJsonObject{{u"uri"_s, file.toString()}}}}
            );
        }
    }
    emit placesAnswered(ticket, asking.answers);
}

qint32 LanguageServers::requestCompletion(const Document *document, qsizetype position, const QString &trigger)
{
    const auto found{m_entries.constFind(document)};
    if (found == m_entries.cend() || found->server == nullptr || found->document == nullptr) {
        return 0;
    }
    LanguageServer *const server{find(found->server)};
    if (server == nullptr || !server->completes()) {
        return 0;
    }
    const TextBuffer &buffer{found->document->textDocument()->buffer()};
    const qsizetype line{buffer.lineAt(position)};
    // The protocol's trigger kinds: invoked (a word, ⌃Space), a trigger character.
    constexpr qint64 invoked{1};
    constexpr qint64 triggerCharacter{2};
    QJsonObject context{{u"triggerKind"_s, trigger.isEmpty() ? invoked : triggerCharacter}};
    if (!trigger.isEmpty()) {
        context.insert(u"triggerCharacter"_s, trigger);
    }
    const qint32 ticket{++m_lastTicket};
    server->request(
        u"textDocument/completion"_s,
        QJsonObject{
            {u"textDocument"_s, QJsonObject{{u"uri"_s, found->uri.toString()}}},
            {u"position"_s, protocolPosition(line, position - buffer.lineStart(line))},
            {u"context"_s, context},
        },
        // A list, or a CompletionList: {isIncomplete, items}.
        [this, wide = qint64{ticket}](const QJsonValue &result) {
            const bool list{result.isObject()};
            emit completionsFound(
                static_cast<qint32>(wide),
                list ? result[u"items"_s].toArray() : result.toArray(),
                list && result[u"isIncomplete"_s].toBool()
            );
        }
    );
    return ticket;
}

qint32 LanguageServers::requestCodeActions(const Document *document, qsizetype start, qsizetype end)
{
    const auto found{m_entries.constFind(document)};
    if (found == m_entries.cend() || found->document == nullptr) {
        return 0;
    }
    const TextDocument &text{*found->document->textDocument()};
    const TextBuffer &buffer{text.buffer()};
    const qsizetype startLine{buffer.lineAt(start)};
    const qsizetype endLine{buffer.lineAt(end)};
    // `=`: braces would nest the array (QJsonArray's initializer list).
    QJsonArray local = lintActions(text, startLine, endLine);
    const qint32 ticket{++m_lastTicket};
    LanguageServer *const server{found->server != nullptr ? find(found->server) : nullptr};
    m_actionsDocument = found->document;
    if (server == nullptr) {
        if (local.isEmpty()) {
            return 0;
        }
        // Told once the caller holds the ticket.
        QTimer::singleShot(0, this, [this, wide = qint64{ticket}, local = std::move(local)] {
            actionsFound(wide, nullptr, local);
        });
        return ticket;
    }
    // The problems on those lines: the server's fixes are for them.
    QJsonArray diagnostics;
    std::ranges::copy_if(
        found->diagnostics,
        std::back_inserter(diagnostics),
        [startLine, endLine](const QJsonValue &item) {
            const QJsonValue range{item[u"range"_s]};
            return range[u"start"_s][u"line"_s].toInteger() <= endLine &&
                   range[u"end"_s][u"line"_s].toInteger() >= startLine;
        }
    );
    server->request(
        u"textDocument/codeAction"_s,
        QJsonObject{
            {u"textDocument"_s, QJsonObject{{u"uri"_s, found->uri.toString()}}},
            {u"range"_s,
             QJsonObject{
                 {u"start"_s, protocolPosition(startLine, start - buffer.lineStart(startLine))},
                 {u"end"_s, protocolPosition(endLine, end - buffer.lineStart(endLine))},
             }},
            {u"context"_s, QJsonObject{{u"diagnostics"_s, diagnostics}}},
        },
        [this, wide = qint64{ticket}, key = found->server, local = std::move(local)](const QJsonValue &result) {
            QJsonArray actions = result.toArray();
            for (const auto &action : local) {
                actions.append(action);
            }
            actionsFound(wide, key, actions);
        }
    );
    return ticket;
}

void LanguageServers::actionsFound(qint64 ticket, const LanguageServer *server, QJsonArray actions)
{
    m_actions = std::move(actions);
    m_actionsServer = server;
    m_actionsTicket = ticket;
    QStringList titles;
    std::ranges::transform(m_actions, std::back_inserter(titles), [](const QJsonValue &action) {
        return action[u"title"_s].toString();
    });
    emit codeActionsFound(static_cast<qint32>(ticket), titles);
}

void LanguageServers::applyCodeAction(qint32 ticket, qint32 index)
{
    if (ticket != m_actionsTicket || index < 0 || index >= m_actions.size()) {
        return;
    }
    const QJsonValue action{m_actions.at(index)};
    // The linter's fix: its changes, in the document.
    if (action[lintChangesKey].isArray()) {
        if (m_actionsDocument != nullptr) {
            applyLintFix(*m_actionsDocument->textDocument(), action[lintChangesKey].toArray());
        }
        return;
    }
    // A CodeAction's edit, then its command; or a bare Command.
    LanguageServer *const server{find(m_actionsServer)};
    if (action[u"edit"_s].isObject()) {
        applyEdit(action[u"edit"_s].toObject(), server != nullptr ? server->destination() : QString{});
    }
    const QJsonValue command{action[u"command"_s].isObject() ? action[u"command"_s] : action};
    if (server != nullptr && command[u"command"_s].isString()) {
        server->request(
            u"workspace/executeCommand"_s,
            QJsonObject{
                {u"command"_s, command[u"command"_s]},
                {u"arguments"_s, command[u"arguments"_s].toArray()},
            },
            [](const QJsonValue &) {}
        );
    }
}

bool LanguageServers::requestFixes(const Document *document, std::function<void(const QUrl &, const QJsonArray &)> done)
{
    const auto found{m_entries.constFind(document)};
    if (found == m_entries.cend() || found->server == nullptr || found->document == nullptr) {
        return false;
    }
    LanguageServer *const server{find(found->server)};
    if (server == nullptr) {
        return false;
    }
    const TextBuffer &buffer{found->document->textDocument()->buffer()};
    const qsizetype last{std::max(qsizetype{0}, buffer.lineCount() - 1)};
    server->request(
        u"textDocument/codeAction"_s,
        QJsonObject{
            {u"textDocument"_s, QJsonObject{{u"uri"_s, found->uri.toString()}}},
            {u"range"_s,
             QJsonObject{
                 {u"start"_s, protocolPosition(0, 0)},
                 {u"end"_s, protocolPosition(last, buffer.lineLength(last))},
             }},
            {u"context"_s,
             QJsonObject{
                 {u"diagnostics"_s, found->diagnostics},
                 {u"only"_s, QJsonArray{u"quickfix"_s, u"source.fixAll"_s}},
             }},
        },
        [this,
         document = QPointer<const Document>{document},
         version = found->version,
         uri = found->uri,
         done = std::move(done)](const QJsonValue &result) {
            const auto entry{m_entries.constFind(document.data())};
            const bool current{document != nullptr && entry != m_entries.cend() && entry->version == version};
            done(uri, current ? result.toArray() : QJsonArray{});
        }
    );
    return true;
}

void LanguageServers::executeCommandFor(const Document *document, const QJsonObject &command)
{
    const auto found{m_entries.constFind(document)};
    LanguageServer *const server{found != m_entries.cend() ? find(found->server) : nullptr};
    if (server == nullptr || !command[u"command"_s].isString()) {
        return;
    }
    server->request(
        u"workspace/executeCommand"_s,
        QJsonObject{{u"command"_s, command[u"command"_s]}, {u"arguments"_s, command[u"arguments"_s].toArray()}},
        [](const QJsonValue &) {}
    );
}

void LanguageServers::applyEditFor(const Document *document, const QJsonObject &edit)
{
    const auto found{m_entries.constFind(document)};
    const LanguageServer *const server{found != m_entries.cend() ? find(found->server) : nullptr};
    applyEdit(edit, server != nullptr ? server->destination() : QString{});
}

void LanguageServers::applyEdit(const QJsonObject &edit, const QString &destination)
{
    // By file: a TextDocumentEdit's edits (creating, renaming and deleting files aside), or "changes".
    QList<std::pair<QUrl, QJsonArray>> files;
    const QJsonArray documentChanges(edit.value(u"documentChanges"_s).toArray());
    for (const QJsonValue change : documentChanges) {
        if (change[u"textDocument"_s].isObject()) {
            files.append({QUrl{change[u"textDocument"_s][u"uri"_s].toString()}, change[u"edits"_s].toArray()});
        }
    }
    const QJsonObject changes{edit.value(u"changes"_s).toObject()};
    for (auto file{changes.begin()}; file != changes.end(); ++file) {
        files.append({QUrl{file.key()}, file.value().toArray()});
    }
    for (const auto &[uri, edits] : std::as_const(files)) {
        const auto open{std::ranges::find_if(m_entries, [&uri](const Entry &entry) { return entry.uri == uri; })};
        Document *const document{
            open != m_entries.end() && open->document != nullptr ? open->document.data()
            : m_opener                                           ? m_opener(kodeUrl(destination, uri))
                                                                 : nullptr
        };
        if (document == nullptr) {
            continue;
        }
        if (!document->loading()) {
            applyTextEdits(*document, edits);
            continue;
        }
        // Opened for it and still being read (a host's file always is): made once its text is there.
        connect(
            document,
            &Document::formatChanged,
            document,
            [document, edits] { applyTextEdits(*document, edits); },
            Qt::SingleShotConnection
        );
    }
}

void LanguageServers::applyTextEdits(Document &document, const QJsonArray &edits)
{
    TextDocument *const text{document.textDocument()};
    const TextBuffer &buffer{text->buffer()};
    QList<TextDocument::Change> made;
    made.reserve(edits.size());
    std::ranges::transform(edits, std::back_inserter(made), [&buffer](const QJsonValue &textEdit) {
        const qsizetype from{positionIn(buffer, textEdit[u"range"_s][u"start"_s])};
        const qsizetype to{positionIn(buffer, textEdit[u"range"_s][u"end"_s])};
        return TextDocument::Change{
            .range = {.position = from, .count = std::max(qsizetype{0}, to - from)},
            .text = textEdit[u"newText"_s].toString(),
        };
    });
    std::ranges::stable_sort(made, {}, [](const TextDocument::Change &change) { return change.range.position; });
    // Apart: one overlapping the one before it is dropped; and none that changes nothing.
    QList<TextDocument::Change> apart;
    for (const TextDocument::Change &change : std::as_const(made)) {
        const bool overlaps{
            !apart.isEmpty() && change.range.position < apart.last().range.position + apart.last().range.count
        };
        const bool same{buffer.text(change.range.position, change.range.count) == change.text};
        if (!overlaps && !same) {
            apart.append(change);
        }
    }
    if (!apart.isEmpty()) {
        text->replaceEach(apart, text->place().caret);
    }
}

bool LanguageServers::format(
    Document *document,
    qsizetype start,
    qsizetype end,
    std::function<bool()> wanted,
    std::function<void(QString)> done
)
{
    const auto found{m_entries.find(document)};
    LanguageServer *const server{
        found != m_entries.end() && found->document != nullptr ? find(found->server) : nullptr
    };
    if (server == nullptr || !server->formats()) {
        return false;
    }
    const TextDocument &text{*document->textDocument()};
    QJsonObject params{
        {u"textDocument"_s, QJsonObject{{u"uri"_s, found->uri.toString()}}},
        {u"options"_s, QJsonObject{{u"tabSize"_s, text.indentWidth()}, {u"insertSpaces"_s, !text.indentWithTabs()}}},
    };
    const bool ranged{start != end && server->formatsRange()};
    if (ranged) {
        const TextBuffer &buffer{text.buffer()};
        const qsizetype from{std::min(start, end)};
        const qsizetype to{std::max(start, end)};
        const qsizetype startLine{buffer.lineAt(from)};
        const qsizetype endLine{buffer.lineAt(to)};
        params.insert(
            u"range"_s,
            QJsonObject{
                {u"start"_s, protocolPosition(startLine, from - buffer.lineStart(startLine))},
                {u"end"_s, protocolPosition(endLine, to - buffer.lineStart(endLine))},
            }
        );
    }
    const QPointer<Document> target{document};
    server->request(
        ranged ? u"textDocument/rangeFormatting"_s : u"textDocument/formatting"_s,
        params,
        [this, target, version = found->version, wanted = std::move(wanted), done = std::move(done)](
            const QJsonValue &result
        ) {
            // An error has no result (none to make is null).
            if (result.isUndefined()) {
                done(tr("The language server could not format it."));
                return;
            }
            const auto entry{m_entries.constFind(target.data())};
            // Edited meanwhile (the edits are for another text), or given up on.
            if (target == nullptr || entry == m_entries.cend() || entry->version != version || !wanted()) {
                done({});
                return;
            }
            applyTextEdits(*target, result.toArray());
            done({});
        }
    );
    return true;
}

QStringList LanguageServers::completionTriggers(const Document *document) const
{
    const auto found{m_entries.constFind(document)};
    if (found == m_entries.cend() || found->server == nullptr) {
        return {};
    }
    const LanguageServer *const server{find(found->server)};
    return server != nullptr ? server->completionTriggers() : QStringList{};
}

void LanguageServers::setBuildFolder(const QUrl &folder, const QUrl &build)
{
    const QUrl key{folder.adjusted(QUrl::StripTrailingSlash)};
    if (key.isEmpty()) {
        return;
    }
    if (build.isEmpty()) {
        if (!m_buildFolders.remove(key)) {
            return;
        }
    } else {
        m_buildFolders.insert(key, build.adjusted(QUrl::StripTrailingSlash));
    }
    emit buildFolderChanged(key);
    restartServers(key, false);
}

QUrl LanguageServers::buildFolder(const QUrl &folder) const
{
    return m_buildFolders.value(folder.adjusted(QUrl::StripTrailingSlash));
}

QString LanguageServers::buildFolderFor(const QUrl &root) const
{
    const QUrl clean{root.adjusted(QUrl::StripTrailingSlash)};
    const auto pairs{m_buildFolders.asKeyValueRange()};
    QUrl deepest;
    QUrl build;
    std::ranges::for_each(pairs, [&](const auto &pair) {
        const auto &[folder, chosen]{pair};
        if (related(folder, clean) && folder.path().size() > deepest.path().size()) {
            deepest = folder;
            build = chosen;
        }
    });
    return build.path(QUrl::FullyDecoded);
}

void LanguageServers::setToolCommand(const QUrl &folder, const QStringList &prefix)
{
    const QUrl key{folder.adjusted(QUrl::StripTrailingSlash)};
    if (!key.isLocalFile()) {
        return;
    }
    const QString name{key.toString()};
    const auto found{m_toolCommands.find(name)};
    if (found == m_toolCommands.end() ? prefix.isEmpty() : found->second.prefix == prefix) {
        return;
    }
    if (found != m_toolCommands.end()) {
        m_toolCommands.erase(found);
    }
    if (!prefix.isEmpty()) {
        m_toolCommands[name].prefix = prefix;
    }
    restartServers(key, true);
}

std::optional<QStringList> LanguageServers::launcherFor(const QUrl &root, const QString &program, QString &launched)
{
    const QUrl clean{root.adjusted(QUrl::StripTrailingSlash)};
    ToolCommand *chosen{nullptr};
    QString folder;
    for (auto &[key, command] : m_toolCommands) {
        if (related(QUrl{key}, clean) && (chosen == nullptr || key.size() > folder.size())) {
            chosen = &command;
            folder = key;
        }
    }
    if (chosen == nullptr) {
        return QStringList{};
    }
    const QString name{QFileInfo{program}.fileName()};
    if (const auto known{chosen->found.constFind(name)}; known != chosen->found.cend()) {
        launched = *known;
        return known->isEmpty() ? QStringList{} : chosen->prefix;
    }
    if (!chosen->wanted.contains(name)) {
        chosen->wanted.append(name);
    }
    lookUpTools(folder);
    return std::nullopt;
}

void LanguageServers::lookUpTools(const QString &folder)
{
    const auto found{m_toolCommands.find(folder)};
    if (found == m_toolCommands.end()) {
        return;
    }
    ToolCommand &command{found->second};
    if (command.wanted.isEmpty() || (command.lookup != nullptr && command.lookup->state() != QProcess::NotRunning)) {
        return;
    }
    command.asked = std::exchange(command.wanted, {});
    command.lookup = std::make_unique<QProcess>();
    QProcessEnvironment environment{QProcessEnvironment::systemEnvironment()};
    environment.insert(u"PATH"_s, searchPath().join(u':'));
    command.lookup->setProcessEnvironment(environment);
    command.lookup->setWorkingDirectory(QUrl{folder}.toLocalFile());
    command.lookup->setStandardErrorFile(QProcess::nullDevice());
    command.lookup->setProgram(command.prefix.first());
    command.lookup->setArguments(
        command.prefix.sliced(1) +
        QStringList{
            u"sh"_s,
            u"-c"_s,
            u"for p; do printf '%s\\t%s\\n' \"$p\" \"$(command -v \"$p\")\"; done"_s,
            u"sh"_s
        } +
        command.asked
    );
    connect(command.lookup.get(), &QProcess::finished, this, [this, folder] { toolsLookedUp(folder); });
    command.lookup->start();
}

void LanguageServers::toolsLookedUp(const QString &folder)
{
    const auto found{m_toolCommands.find(folder)};
    if (found == m_toolCommands.end()) {
        return;
    }
    ToolCommand &command{found->second};
    // Each asked once: one not told (the container failed) runs here.
    std::ranges::for_each(command.asked, [&command](const QString &name) { command.found.insert(name, QString{}); });
    const QString output{QString::fromUtf8(command.lookup->readAllStandardOutput())};
    for (const QStringView line : QStringView{output}.split(u'\n', Qt::SkipEmptyParts)) {
        const qsizetype tab{line.indexOf(u'\t')};
        const QString name{line.first(std::max(tab, qsizetype{0})).toString()};
        if (tab > 0 && command.asked.contains(name) && line.sliced(tab + 1).startsWith(u'/')) {
            command.found.insert(name, line.sliced(tab + 1).trimmed().toString());
        }
    }
    command.asked.clear();
    command.lookup.release()->deleteLater();
    lookUpTools(folder);
    // The documents waiting for it.
    const QUrl key{folder};
    QList<const Document *> waiting;
    for (auto entry{m_entries.cbegin()}; entry != m_entries.cend(); ++entry) {
        if (entry->server == nullptr && entry->document != nullptr && entry->document->fileUrl().isLocalFile() &&
            related(key, rootFor(entry->document->fileUrl().toLocalFile()))) {
            waiting.append(entry.key());
        }
    }
    std::ranges::for_each(waiting, [this](const Document *document) {
        if (const auto entry{m_entries.find(document)}; entry != m_entries.end()) {
            bind(*entry);
        }
    });
}

void LanguageServers::restartServers(const QUrl &folder, bool all)
{
    const auto affected{[&folder, &all](const std::unique_ptr<LanguageServer> &server) {
        const QUrl root{
            server->destination().isEmpty() ? server->root()
                                            : remote::ssh::fileUrl(server->destination(), server->root().path())
        };
        return (all || readsBuild(server->program())) && related(folder, root.adjusted(QUrl::StripTrailingSlash));
    }};
    QSet<const LanguageServer *> stopped;
    std::ranges::for_each(m_servers, [&](const std::unique_ptr<LanguageServer> &server) {
        if (affected(server)) {
            stopped.insert(server.get());
        }
    });
    if (stopped.isEmpty()) {
        return;
    }
    QList<const Document *> rebound;
    for (auto entry{m_entries.begin()}; entry != m_entries.end(); ++entry) {
        if (stopped.contains(entry->server)) {
            unbind(*entry);
            rebound.append(entry.key());
        }
    }
    std::erase_if(m_servers, affected);
    std::ranges::for_each(rebound, [this](const Document *document) {
        if (const auto found{m_entries.find(document)}; found != m_entries.end()) {
            bind(*found);
        }
    });
}

qint32 LanguageServers::switchHeaderSource(const Document *document)
{
    if (document == nullptr || document->fileUrl().isEmpty()) {
        return 0;
    }
    const qint32 ticket{++m_lastTicket};
    const auto answer{[this, wide = qint64{ticket}](const QUrl &file) {
        QVariantList list;
        if (!file.isEmpty()) {
            list.append(QVariantMap{
                {u"file"_s, file},
                {u"line"_s, -1},
                {u"column"_s, 0},
                {u"label"_s, file.fileName()},
            });
        }
        emit locationsFound(static_cast<qint32>(wide), list);
    }};
    // Beside it on this Mac; a host's files are clangd's to tell.
    if (const QString beside{
            document->fileUrl().isLocalFile() ? counterpart(document->fileUrl().toLocalFile()) : QString{}
        };
        !beside.isEmpty()) {
        // After the caller has its ticket.
        QTimer::singleShot(0, this, [answer, beside] { answer(QUrl::fromLocalFile(beside)); });
        return ticket;
    }
    // clangd knows the project's: textDocument/switchSourceHeader, its own.
    const auto found{m_entries.constFind(document)};
    if (found == m_entries.cend() || found->server == nullptr) {
        QTimer::singleShot(0, this, [answer] { answer({}); });
        return ticket;
    }
    LanguageServer *const server{find(found->server)};
    if (server == nullptr || !isClangd(server->program())) {
        QTimer::singleShot(0, this, [answer] { answer({}); });
        return ticket;
    }
    server->request(
        u"textDocument/switchSourceHeader"_s,
        QJsonObject{{u"uri"_s, found->uri.toString()}},
        [answer, destination = server->destination()](const QJsonValue &result) {
            answer(kodeUrl(destination, QUrl{result.toString()}));
        }
    );
    return ticket;
}

void LanguageServers::add(Document *document)
{
    m_entries.insert(document, Entry{.document = document, .uri = {}, .server = nullptr, .version = 0});
    const TextDocument *const text{document->textDocument()};
    connect(document, &Document::fileUrlChanged, this, [this, document] { scheduleBind(document); });
    connect(document, &Document::loadingChanged, this, [this, document] { scheduleBind(document); });
    connect(text, &TextDocument::syntaxChanged, this, [this, document] { scheduleBind(document); });
    connect(
        text,
        &TextDocument::replaced,
        this,
        [this, document](qsizetype position, const QString &removed, const QString &inserted) {
            documentEdited(document, position, removed, inserted);
        }
    );
    connect(text, &TextDocument::reset, this, [this, document] { documentReset(document); });
    scheduleBind(document);
}

void LanguageServers::remove(const Document *document)
{
    const auto found{m_entries.find(document)};
    if (found == m_entries.end()) {
        return;
    }
    unbind(*found);
    if (found->document != nullptr) {
        disconnect(found->document, nullptr, this, nullptr);
        disconnect(found->document->textDocument(), nullptr, this, nullptr);
    }
    m_toBind.remove(document);
    m_semanticPending.remove(document);
    m_entries.erase(found);
}

void LanguageServers::scheduleBind(const Document *document)
{
    m_toBind.insert(document);
    m_bindTimer.start();
}

void LanguageServers::bindScheduled()
{
    for (const Document *document : std::as_const(m_toBind)) {
        if (const auto found{m_entries.find(document)}; found != m_entries.end()) {
            bind(*found);
        }
    }
    m_toBind.clear();
}

void LanguageServers::bind(Entry &entry)
{
    unbind(entry);
    Document *const document{entry.document};
    if (enabled() && document != nullptr && !document->loading() && document->fileUrl().scheme() == u"ssh"_s) {
        bindRemote(entry);
        return;
    }
    if (!enabled() || m_shellPath.isEmpty() || document == nullptr || document->loading() ||
        !document->fileUrl().isLocalFile()) {
        return;
    }
    const TextDocument *const text{document->textDocument()};
    if (text->length() > maxLength) {
        return;
    }
    const std::optional<Choice> choice{serverFor(text->syntax())};
    if (!choice.has_value()) {
        return;
    }
    const QString file{document->fileUrl().toLocalFile()};
    const QUrl root{rootFor(file)};
    QString launched;
    const std::optional<QStringList> launcher{launcherFor(root, choice->path, launched)};
    if (!launcher.has_value()) {
        return;
    }
    const QString chosen{buildFolderFor(root)};
    Program program{.path = launcher->isEmpty() ? choice->path : launched, .arguments = choice->arguments};
    if (QFileInfo{program.path}.fileName() == u"qmlls"_s && !program.arguments.contains(u"-b"_s)) {
        program.arguments << qmllsArguments(root.toLocalFile(), chosen);
    }
    LanguageServer *const server{
        this->server(program.path, program.arguments, serverOptions(program, root, chosen), root, nullptr, *launcher)
    };
    entry.server = server;
    entry.uri = QUrl::fromLocalFile(file);
    entry.languageId = choice->languageId;
    entry.version = 1;
    server->notify(
        u"textDocument/didOpen"_s,
        QJsonObject{
            {u"textDocument"_s,
             QJsonObject{
                 {u"uri"_s, entry.uri.toString()},
                 {u"languageId"_s, choice->languageId},
                 {u"version"_s, entry.version},
                 {u"text"_s, text->text()},
             }}
        }
    );
    showStatus(entry);
    scheduleSemantic(document);
}

void LanguageServers::bindRemote(Entry &entry)
{
    const Document *const document{entry.document};
    TextDocument const *const text{entry.document->textDocument()};
    remote::Host *const host{remote::Hosts::shared().forUrl(document->fileUrl())};
    const Language *const language{languageFor(text->syntax())};
    if (host == nullptr || language == nullptr || text->length() > maxLength) {
        return;
    }
    QStringList names;
    std::ranges::transform(language->servers, std::back_inserter(names), [](const Candidate &candidate) {
        return QString{candidate.program};
    });
    const QString path{document->fileUrl().path()};
    const QPointer<LanguageServers> self{this};
    const QPointer<const Document> pointer{document};
    const QString destination{host->destination()};
    const QStringList folders{foldersOn(destination)};
    host->whenOnline(this, [self, pointer, names, path, destination, folders](auto connection) {
        if (!connection || pointer == nullptr) {
            return;
        }
        remote::Connection &link{connection->get()};
        link.request(
            u"process/which"_s,
            {{u"names"_s, QJsonArray::fromStringList(names)}, {u"folders"_s, QJsonArray::fromStringList(folders)}},
            [self, pointer, path, destination, &link](const remote::Connection::Result &which) {
                if (self == nullptr || pointer == nullptr || !which) {
                    return;
                }
                const QJsonObject found{which->toObject().value(u"found"_s).toObject()};
                const QStringList gits{gitsAbove(path)};
                remote::files::stat(link, gits, [self, pointer, found, destination](auto entries) {
                    if (self == nullptr || pointer == nullptr || !entries) {
                        return;
                    }
                    QStringList present;
                    std::ranges::for_each(*entries, [&present](const remote::files::Entry &entry) {
                        if (entry.type != u"missing"_s && entry.type != u"error"_s) {
                            present.append(entry.name);
                        }
                    });
                    self->startRemote(pointer, destination, found, present);
                });
            }
        );
    });
}

void LanguageServers::startRemote(
    const Document *document,
    const QString &destination,
    const QJsonObject &found,
    const QStringList &gits
)
{
    const auto entry{m_entries.find(document)};
    remote::Host const *const host{remote::Hosts::shared().forUrl(document->fileUrl())};
    if (entry == m_entries.end() || entry->server != nullptr || entry->document == nullptr || host == nullptr ||
        host->destination() != destination) {
        return;
    }
    TextDocument const *const text{entry->document->textDocument()};
    const Language *const language{languageFor(text->syntax())};
    if (language == nullptr) {
        return;
    }
    const auto candidate{std::ranges::find_if(language->servers, [&found](const Candidate &candidate) {
        return found.contains(QString{candidate.program});
    })};
    if (candidate == language->servers.end()) {
        return;
    }
    const QString path{document->fileUrl().path()};
    // The nearest .git above (gits come deepest first), else the file's folder.
    const QString folder{
        gits.isEmpty() ? path.left(std::max(qsizetype{1}, path.lastIndexOf(u'/'))) : gits.first().chopped(5)
    };
    const QUrl root{QUrl::fromLocalFile(folder.isEmpty() ? u"/"_s : folder)};
    const QString program{found.value(QString{candidate->program}).toString()};
    QStringList arguments{QString{candidate->arguments}.split(u' ', Qt::SkipEmptyParts)};
    if (isClangd(program)) {
        arguments << u"-j=%1"_s.arg(m_clangdThreads) << u"--background-index-priority=low"_s;
    }
    const bool qmlls{QFileInfo{program}.fileName() == u"qmlls"_s};
    if (!isClangd(program) && !qmlls) {
        launchRemote(document, program, arguments, formatterOptions(program), root, QString{language->id});
        return;
    }
    // As here: the build folder clangd would miss, the one qmlls reads the project's modules from.
    remote::Connection *const link{host->connection()};
    if (link != nullptr) {
        findRemoteBuild(
            *link,
            RemoteLaunch{
                .document = document,
                .program = program,
                .arguments = arguments,
                .root = root,
                .languageId = QString{language->id},
                .name = qmlls ? u"CMakeCache.txt"_s : u"compile_commands.json"_s,
                .qmlls = qmlls ? 1 : 0,
            }
        );
    }
}

void LanguageServers::findRemoteBuild(remote::Connection &link, const RemoteLaunch &launch)
{
    if (launch.document != nullptr) {
        QUrl root{launch.document->fileUrl()};
        root.setPath(launch.root.path());
        if (const QString chosen{buildFolderFor(root)}; !chosen.isEmpty()) {
            launchWithBuild(launch, chosen, false);
            return;
        }
    }
    const QPointer<LanguageServers> self{this};
    const QPointer<remote::Connection> connection{&link};
    remote::files::list(link, launch.root.path(), [self, connection, launch](const auto &top) {
        if (self != nullptr && connection != nullptr) {
            self->listedRemoteRoot(*connection, launch, top ? *top : QList<remote::files::Entry>{});
        }
    });
}

void LanguageServers::listedRemoteRoot(
    remote::Connection &link,
    const RemoteLaunch &launch,
    const QList<remote::files::Entry> &top
)
{
    const QPointer<LanguageServers> self{this};
    const QPointer<remote::Connection> connection{&link};
    const QString root{launch.root.path()};
    remote::files::list(link, root + u"/build"_s, [self, connection, launch, top, root](const auto &below) {
        if (self == nullptr || connection == nullptr) {
            return;
        }
        // root/name and root/build/name first, then each folder's.
        QStringList candidates{root + u'/' + launch.name, root + u"/build/"_s + launch.name};
        const auto add{[&candidates, &launch](const QString &parent, const QList<remote::files::Entry> &entries) {
            std::ranges::for_each(entries, [&](const remote::files::Entry &entry) {
                if (entry.isFolder()) {
                    candidates.append(parent + u'/' + entry.name + u'/' + launch.name);
                }
            });
        }};
        add(root, top);
        add(root + u"/build"_s, below ? *below : QList<remote::files::Entry>{});
        remote::files::stat(*connection, candidates, [self, launch](const auto &entries) {
            if (self != nullptr) {
                self->remoteBuildFound(launch, entries ? *entries : QList<remote::files::Entry>{});
            }
        });
    });
}

void LanguageServers::remoteBuildFound(const RemoteLaunch &launch, const QList<remote::files::Entry> &entries)
{
    if (launch.document == nullptr) {
        return;
    }
    const auto present{[](const remote::files::Entry &entry) { return entry.type == u"file"_s; }};
    const QString root{launch.root.path()};
    // Beside the root (or in root/build): clangd finds it by itself.
    const bool beside{entries.size() >= 2 && std::ranges::any_of(entries.first(2), present)};
    QString build{beside ? root + u"/build"_s : QString{}};
    if (!beside && entries.size() > 2) {
        const QList<remote::files::Entry> rest{entries.sliced(2)};
        const auto newest{std::ranges::max_element(rest, {}, [&present](const remote::files::Entry &entry) {
            return present(entry) ? entry.version.seconds : std::numeric_limits<qint64>::min();
        })};
        if (newest != rest.cend() && present(*newest)) {
            build = newest->name.left(newest->name.lastIndexOf(u'/'));
        }
    }
    launchWithBuild(launch, build, beside);
}

void LanguageServers::launchWithBuild(const RemoteLaunch &launch, const QString &build, bool beside)
{
    if (launch.document == nullptr) {
        return;
    }
    QStringList arguments{launch.arguments};
    QJsonObject options;
    if (launch.qmlls != 0) {
        arguments << u"--no-cmake-calls"_s;
        if (!build.isEmpty()) {
            arguments << u"-b"_s << build;
        }
    } else {
        options.insert(u"clangdFileStatus"_s, true);
        if (!beside && !build.isEmpty()) {
            options.insert(u"compilationDatabasePath"_s, build);
        }
    }
    launchRemote(launch.document, launch.program, arguments, options, launch.root, launch.languageId);
}

void LanguageServers::launchRemote(
    const Document *document,
    const QString &program,
    const QStringList &arguments,
    const QJsonObject &options,
    const QUrl &root,
    const QString &languageId
)
{
    const auto entry{m_entries.find(document)};
    remote::Host *const host{remote::Hosts::shared().forUrl(document->fileUrl())};
    if (entry == m_entries.end() || entry->server != nullptr || entry->document == nullptr || host == nullptr) {
        return;
    }
    TextDocument const *const text{entry->document->textDocument()};
    const QString path{document->fileUrl().path()};
    LanguageServer *const server{this->server(program, arguments, options, root, host)};
    entry->server = server;
    entry->uri = QUrl::fromLocalFile(path);
    entry->languageId = languageId;
    entry->version = 1;
    server->notify(
        u"textDocument/didOpen"_s,
        QJsonObject{
            {u"textDocument"_s,
             QJsonObject{
                 {u"uri"_s, entry->uri.toString()},
                 {u"languageId"_s, entry->languageId},
                 {u"version"_s, entry->version},
                 {u"text"_s, text->text()},
             }}
        }
    );
    showStatus(*entry);
    scheduleSemantic(document);
}

void LanguageServers::scheduleSemantic(const Document *document)
{
    m_semanticPending.insert(document);
    m_semanticTimer.start();
}

void LanguageServers::semanticScheduled()
{
    for (const Document *document : std::as_const(m_semanticPending)) {
        if (const auto found{m_entries.find(document)}; found != m_entries.end()) {
            requestSemantic(*found);
        }
    }
    m_semanticPending.clear();
}

void LanguageServers::requestSemantic(Entry &entry)
{
    LanguageServer *const server{entry.server != nullptr ? find(entry.server) : nullptr};
    if (server == nullptr || entry.document == nullptr || !server->semanticTokens()) {
        return;
    }
    const bool delta{server->semanticDelta() && !entry.semanticResultId.isEmpty()};
    QJsonObject params{{u"textDocument"_s, QJsonObject{{u"uri"_s, entry.uri.toString()}}}};
    if (delta) {
        params.insert(u"previousResultId"_s, entry.semanticResultId);
    }
    const Document *const document{entry.document};
    server->request(
        delta ? u"textDocument/semanticTokens/full/delta"_s : u"textDocument/semanticTokens/full"_s,
        params,
        [this, document, version = entry.version](const QJsonValue &result) {
            semanticTokensFound(document, version, result);
        }
    );
}

void LanguageServers::semanticTokensFound(const Document *document, qint64 version, const QJsonValue &result)
{
    const auto found{m_entries.find(document)};
    if (found == m_entries.end() || found->document == nullptr || found->server == nullptr || !result.isObject()) {
        return;
    }
    // Edited since: these would land on moved text; the edit asked again.
    if (version != found->version) {
        return;
    }
    if (result[u"edits"_s].isArray()) {
        applyTokenEdits(found->semanticData, result[u"edits"_s].toArray());
    } else {
        const QJsonArray data(result[u"data"_s].toArray());
        found->semanticData.clear();
        found->semanticData.reserve(data.size());
        std::ranges::transform(data, std::back_inserter(found->semanticData), [](const QJsonValue &value) {
            return static_cast<quint32>(value.toInteger());
        });
    }
    found->semanticResultId = result[u"resultId"_s].toString();
    const LanguageServer *const server{find(found->server)};
    if (server == nullptr) {
        return;
    }
    const bool qml{found->languageId == u"qml"_s};
    const SemanticLegend legend{server->tokenTypes(), server->tokenModifiers(), qml};
    TextDocument *const text{found->document->textDocument()};
    QList<QList<TextDocument::SemanticToken>> lines{
        decodeTokens(found->semanticData, legend, text->buffer().lineCount())
    };
    if (qml) {
        refineQmlTokens(lines, text->buffer());
    }
    text->setSemanticTokens(std::move(lines));
}

void LanguageServers::unbind(Entry &entry)
{
    if (entry.server == nullptr) {
        return;
    }
    if (LanguageServer *const server{find(entry.server)}; server != nullptr) {
        server->notify(
            u"textDocument/didClose"_s,
            QJsonObject{{u"textDocument"_s, QJsonObject{{u"uri"_s, entry.uri.toString()}}}}
        );
    }
    entry.server = nullptr;
    entry.fileState.clear();
    entry.semanticData.clear();
    entry.semanticResultId.clear();
    if (entry.document == nullptr) {
        return;
    }
    TextDocument *const text{entry.document->textDocument()};
    text->setLanguageServer({}, {});
    text->setSemanticTokens({});
    if (!text->diagnostics().isEmpty()) {
        text->setDiagnostics({});
    }
}

void LanguageServers::showStatus(const Entry &entry)
{
    if (entry.document == nullptr || entry.server == nullptr) {
        return;
    }
    const LanguageServer *const server{find(entry.server)};
    // clangd's "idle" and the like: done with this file.
    const bool analyzing{!entry.fileState.isEmpty() && entry.fileState != u"idle"_s};
    entry.document->textDocument()->setLanguageServer(
        QFileInfo{server->program()}.fileName(),
        analyzing ? tr("Analyzing") : server->activity(),
        server->formats()
    );
}

void LanguageServers::fileStatusChanged(const LanguageServer *server, const QUrl &uri, const QString &state)
{
    const auto found{std::ranges::find_if(m_entries, [server, &uri](const Entry &entry) {
        return entry.server == server && entry.uri == uri;
    })};
    if (found == m_entries.end()) {
        return;
    }
    found->fileState = state;
    showStatus(*found);
}

void LanguageServers::activityChanged(const LanguageServer *server)
{
    for (const Entry &entry : std::as_const(m_entries)) {
        if (entry.server == server) {
            showStatus(entry);
        }
    }
}

void LanguageServers::documentEdited(
    const Document *document,
    qsizetype position,
    const QString &removed,
    const QString &inserted
)
{
    const auto found{m_entries.find(document)};
    if (found == m_entries.end() || found->server == nullptr || found->document == nullptr) {
        return;
    }
    LanguageServer *const server{find(found->server)};
    const TextBuffer &buffer{found->document->textDocument()->buffer()};
    QJsonObject change;
    if (server->incrementalSync()) {
        // The range is in the text before the edit: from the start (which
        // the edit leaves where it was) over what it removed.
        const qsizetype line{buffer.lineAt(position)};
        const qsizetype character{position - buffer.lineStart(line)};
        const qsizetype removedLines{removed.count(u'\n')};
        const qsizetype endCharacter{
            removedLines == 0 ? character + removed.size() : removed.size() - removed.lastIndexOf(u'\n') - 1
        };
        change = {
            {u"range"_s,
             QJsonObject{
                 {u"start"_s, protocolPosition(line, character)},
                 {u"end"_s, protocolPosition(line + removedLines, endCharacter)}
             }},
            {u"text"_s, inserted},
        };
    } else {
        change = {{u"text"_s, buffer.toString()}};
    }
    server->notify(
        u"textDocument/didChange"_s,
        QJsonObject{
            {u"textDocument"_s, QJsonObject{{u"uri"_s, found->uri.toString()}, {u"version"_s, ++found->version}}},
            {u"contentChanges"_s, QJsonArray{change}},
        }
    );
    scheduleSemantic(document);
}

void LanguageServers::documentReset(const Document *document)
{
    const auto found{m_entries.find(document)};
    if (found == m_entries.end() || found->server == nullptr || found->document == nullptr) {
        return;
    }
    find(found->server)
        ->notify(
            u"textDocument/didChange"_s,
            QJsonObject{
                {u"textDocument"_s, QJsonObject{{u"uri"_s, found->uri.toString()}, {u"version"_s, ++found->version}}},
                {u"contentChanges"_s, QJsonArray{QJsonObject{{u"text"_s, found->document->textDocument()->text()}}}},
            }
        );
    scheduleSemantic(document);
}

void LanguageServers::diagnosticsPublished(
    const LanguageServer *server,
    const QUrl &uri,
    qint64 version,
    const QJsonArray &list
)
{
    const auto found{std::ranges::find_if(m_entries, [server, &uri](const Entry &entry) {
        return entry.server == server && entry.uri == uri;
    })};
    // Diagnostics of an older version would land on moved text: newer ones follow.
    if (found == m_entries.end() || found->document == nullptr || (version >= 0 && version != found->version)) {
        return;
    }
    TextDocument *const text{found->document->textDocument()};
    const TextBuffer &buffer{text->buffer()};
    const QUrl &documentUri{found->uri};
    QList<TextDocument::Diagnostic> diagnostics;
    diagnostics.reserve(list.size());
    std::ranges::transform(list, std::back_inserter(diagnostics), [&buffer, &documentUri](const QJsonValue &item) {
        return diagnosticOf(buffer, documentUri, item);
    });
    // Kept to send back with a code action request, without their fixes.
    found->diagnostics = {};
    std::ranges::transform(list, std::back_inserter(found->diagnostics), [](const QJsonValue &item) {
        QJsonObject diagnostic{item.toObject()};
        diagnostic.remove(u"codeActions"_s);
        return diagnostic;
    });
    text->setDiagnostics(std::move(diagnostics));
}

void LanguageServers::serverFinished(const LanguageServer *server)
{
    // A host's server gone with its connection: its documents bind again once the host is back.
    const LanguageServer *const finished{find(server)};
    remote::Host *const host{
        finished != nullptr && !finished->destination().isEmpty()
            ? remote::Hosts::shared().host(finished->destination())
            : nullptr
    };
    // Offline: lost and retried (not disconnected on purpose, nor failed).
    const bool lost{host != nullptr && host->state() == remote::Host::State::Offline};
    for (Entry &entry : m_entries) {
        if (entry.server != server) {
            continue;
        }
        if (lost && entry.document != nullptr) {
            const QPointer<const Document> document{entry.document.data()};
            host->whenOnline(this, [this, document](const auto &connection) {
                const auto again{document != nullptr ? m_entries.find(document.data()) : m_entries.end()};
                if (connection && again != m_entries.end() && again->server == nullptr) {
                    bind(*again);
                }
            });
        }
        entry.server = nullptr;
        entry.fileState.clear();
        entry.semanticData.clear();
        entry.semanticResultId.clear();
        if (entry.document != nullptr) {
            entry.document->textDocument()->setDiagnostics({});
            entry.document->textDocument()->setLanguageServer({}, {});
            entry.document->textDocument()->setSemanticTokens({});
        }
    }
    std::erase_if(m_servers, [server](const std::unique_ptr<LanguageServer> &owned) { return owned.get() == server; });
}

LanguageServer *LanguageServers::server(
    const QString &program,
    const QStringList &arguments,
    const QJsonObject &options,
    const QUrl &root,
    remote::Host *host,
    const QStringList &launcher
)
{
    const QString destination{host != nullptr ? host->destination() : QString{}};
    const auto found{std::ranges::find_if(m_servers, [&](const std::unique_ptr<LanguageServer> &server) {
        return server->program() == program && server->arguments() == arguments && server->root() == root &&
               server->destination() == destination && server->launcher() == launcher;
    })};
    if (found != m_servers.cend()) {
        return found->get();
    }
    auto started{
        host != nullptr
            ? std::make_unique<LanguageServer>(*host, program, arguments, options, root)
            : std::make_unique<LanguageServer>(program, arguments, options, searchPath().join(u':'), root, launcher)
    };
    const LanguageServer *const key{started.get()};
    connect(
        started.get(),
        &LanguageServer::diagnosticsPublished,
        this,
        [this, key](const QUrl &uri, qint64 version, const QJsonArray &list) {
            diagnosticsPublished(key, uri, version, list);
        }
    );
    connect(
        started.get(),
        &LanguageServer::fileStatusChanged,
        this,
        [this, key](const QUrl &uri, const QString &state) { fileStatusChanged(key, uri, state); }
    );
    connect(started.get(), &LanguageServer::activityChanged, this, [this, key] { activityChanged(key); });
    connect(started.get(), &LanguageServer::editRequested, this, [this, destination](const QJsonObject &edit) {
        applyEdit(edit, destination);
    });
    connect(started.get(), &LanguageServer::semanticTokensRefresh, this, [this, key] {
        for (const Entry &entry : std::as_const(m_entries)) {
            if (entry.server == key) {
                scheduleSemantic(entry.document);
            }
        }
    });
    // Queued: the server is deleted then, not from its own signal.
    connect(started.get(), &LanguageServer::finished, this, [this, key] { serverFinished(key); }, Qt::QueuedConnection);
    m_servers.emplace_back(std::move(started));
    return m_servers.back().get();
}

LanguageServer *LanguageServers::find(const LanguageServer *server) const
{
    const auto found{std::ranges::find(m_servers, server, &std::unique_ptr<LanguageServer>::get)};
    return found != m_servers.cend() ? found->get() : nullptr;
}

} // namespace kode::lsp
