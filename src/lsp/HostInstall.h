#pragma once

#include <QByteArrayView>
#include <QLatin1StringView>
#include <QString>
#include <QStringView>

namespace kode::lsp
{

// How a language server is installed on a Linux host, by its distribution's
// family: the package where the distribution has one, else `any`, a command
// that works on any of them (npm, pipx, cargo, go…). "{arch}" in `any` is
// the host's ("x64", "arm64": a release's download).
struct LinuxPackages {
    QLatin1StringView debian;
    QLatin1StringView fedora;
    QLatin1StringView arch;
    QLatin1StringView suse;
    QLatin1StringView alpine;
    QLatin1StringView any;
};

// A family of distributions, by its package manager.
enum class Distro : quint8 {
    Unknown,
    // apt: Debian, Ubuntu, Mint, Pop!_OS…
    Debian,
    // dnf: Fedora, RHEL, Rocky, AlmaLinux, CentOS…
    Fedora,
    // pacman: Arch, Manjaro, EndeavourOS…
    Arch,
    // zypper: openSUSE, SLES.
    Suse,
    // apk: Alpine.
    Alpine,
};

// The family /etc/os-release names: its ID, else the first of its ID_LIKE known.
[[nodiscard]] Distro distroOf(QByteArrayView osRelease);
// "Debian/Ubuntu (apt)"…; empty when unknown.
[[nodiscard]] QString distroName(Distro distro);
// What to paste in the host's terminal: its family's package, else `any`;
// empty when neither. `machine` as uname -m tells it (x86_64, aarch64, arm64).
[[nodiscard]] QString installCommand(const LinuxPackages &packages, Distro distro, QStringView machine);

} // namespace kode::lsp
