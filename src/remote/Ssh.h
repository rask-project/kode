#pragma once

#include <QByteArrayView>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

// How Kode talks to OpenSSH: the options it adds over the user's config and
// the commands it runs on the host (POSIX sh, whatever the login shell).
namespace kode::remote::ssh
{

// A destination as ~/.ssh/config or the user names it ("box", "me@box",
// "ssh://me@box:2222"). Refused when it could be read as an option or holds
// spaces or control characters.
[[nodiscard]] bool validDestination(const QString &destination);

// The destination an ssh:// URL names ("me@box", "box"; with a port, the
// URL form ssh takes: "ssh://me@box:2222"); empty for any other URL.
[[nodiscard]] QString destinationOf(const QUrl &url);
// The ssh:// URL of `path` on `destination`.
[[nodiscard]] QUrl fileUrl(const QString &destination, const QString &path);

// ssh's arguments for `remoteCommand` on `destination`: one master
// connection per host (ControlMaster in `controlFolder`), no forwarding of
// the agent, X11 or ports, dead links noticed; with `identity`, that
// private key offered too.
[[nodiscard]] QStringList arguments(
    const QString &destination,
    const QString &controlFolder,
    const QString &remoteCommand,
    const QString &identity = {}
);
// ssh's arguments for closing `destination`'s master connection: the next
// one signs in again.
[[nodiscard]] QStringList exitArguments(const QString &destination, const QString &controlFolder);

// `text` as one word for sh.
[[nodiscard]] QString quote(const QString &text);

// The command line (for sh) of an interactive login shell in `path` on
// `destination`, through its master connection: a terminal's.
[[nodiscard]] QString loginShellCommand(
    const QString &destination,
    const QString &controlFolder,
    const QString &path,
    const QString &identity = {}
);

// Prints the host's system, architecture, home and the SHA-256 of the
// agent of `version` installed there ("none" when missing).
[[nodiscard]] QString probeCommand(const QString &version);
// Installs the agent arriving on stdin for `version` (folders 0700, other
// versions removed), then prints its SHA-256.
[[nodiscard]] QString installCommand(const QString &version);
// Runs the installed agent's bridge.
[[nodiscard]] QString bridgeCommand(const QString &home, const QString &version);

// Adds the public key arriving on stdin (one line) to ~/.ssh/authorized_keys,
// unless it is there (folders and file the user's only).
[[nodiscard]] QString keyInstallCommand();
// ssh's arguments for checking that `destination` takes the private key
// `identity` (only that one): no password asked, no master connection reused.
[[nodiscard]] QStringList keyCheckArguments(const QString &destination, const QString &identity);

// The line of ssh's output (stderr) that tells why it failed, for one line
// of UI: it repeats its tries and ends with the reason, "user@host: " dropped.
[[nodiscard]] QString failureReason(const QString &output);

struct Probe {
    // "linux", "darwin"…
    QString os;
    // "x86_64", "arm64"
    QString arch;
    QString home;
    // Empty when no agent is installed.
    QString hash;
};
[[nodiscard]] std::optional<Probe> parseProbe(QByteArrayView output);

// ssh failed for a reason that may pass (the network), not one that will
// not (authentication, a host key, an unknown name).
[[nodiscard]] bool isTransient(const QString &error);

// The hosts named in an ssh config file (and the files it includes), without
// patterns.
[[nodiscard]] QStringList configuredHosts(const QString &configPath);

} // namespace kode::remote::ssh
