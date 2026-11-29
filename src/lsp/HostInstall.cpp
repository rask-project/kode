#include "HostInstall.h"

#include <QStringList>

#include <algorithm>
#include <array>
#include <utility>

namespace kode::lsp
{

namespace
{

// os-release's `key`, its quotes taken off.
QString valueOf(QByteArrayView osRelease, QByteArrayView key)
{
    while (!osRelease.isEmpty()) {
        const qsizetype newline{osRelease.indexOf('\n')};
        const QByteArrayView line{(newline < 0 ? osRelease : osRelease.first(newline)).trimmed()};
        osRelease = newline < 0 ? QByteArrayView{} : osRelease.sliced(newline + 1);
        if (line.size() <= key.size() || !line.startsWith(key) || line.at(key.size()) != '=') {
            continue;
        }
        QByteArrayView value{line.sliced(key.size() + 1)};
        if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front()) {
            value = value.sliced(1, value.size() - 2);
        }
        return QString::fromUtf8(value).toLower();
    }
    return {};
}

Distro familyOf(const QString &id)
{
    static constexpr std::array<std::pair<QLatin1StringView, Distro>, 14> known{{
        {QLatin1StringView{"debian"}, Distro::Debian},
        {QLatin1StringView{"ubuntu"}, Distro::Debian},
        {QLatin1StringView{"fedora"}, Distro::Fedora},
        {QLatin1StringView{"rhel"}, Distro::Fedora},
        {QLatin1StringView{"centos"}, Distro::Fedora},
        {QLatin1StringView{"rocky"}, Distro::Fedora},
        {QLatin1StringView{"almalinux"}, Distro::Fedora},
        {QLatin1StringView{"arch"}, Distro::Arch},
        {QLatin1StringView{"manjaro"}, Distro::Arch},
        {QLatin1StringView{"suse"}, Distro::Suse},
        {QLatin1StringView{"opensuse"}, Distro::Suse},
        {QLatin1StringView{"opensuse-leap"}, Distro::Suse},
        {QLatin1StringView{"opensuse-tumbleweed"}, Distro::Suse},
        {QLatin1StringView{"alpine"}, Distro::Alpine},
    }};
    const auto found{std::ranges::find(known, id, &std::pair<QLatin1StringView, Distro>::first)};
    return found == known.end() ? Distro::Unknown : found->second;
}

} // namespace

Distro distroOf(QByteArrayView osRelease)
{
    if (const Distro own{familyOf(valueOf(osRelease, "ID"))}; own != Distro::Unknown) {
        return own;
    }
    const QStringList like{valueOf(osRelease, "ID_LIKE").split(u' ', Qt::SkipEmptyParts)};
    for (const QString &id : like) {
        if (const Distro family{familyOf(id)}; family != Distro::Unknown) {
            return family;
        }
    }
    return Distro::Unknown;
}

QString distroName(Distro distro)
{
    switch (distro) {
    case Distro::Debian:
        return QStringLiteral("Debian/Ubuntu (apt)");
    case Distro::Fedora:
        return QStringLiteral("Fedora/RHEL (dnf)");
    case Distro::Arch:
        return QStringLiteral("Arch (pacman)");
    case Distro::Suse:
        return QStringLiteral("openSUSE (zypper)");
    case Distro::Alpine:
        return QStringLiteral("Alpine (apk)");
    case Distro::Unknown:
        return {};
    }
    return {};
}

QString installCommand(const LinuxPackages &packages, Distro distro, QStringView machine)
{
    const std::pair<QLatin1StringView, QLatin1StringView> manager{[&] {
        switch (distro) {
        case Distro::Debian:
            return std::pair{packages.debian, QLatin1StringView{"sudo apt install -y "}};
        case Distro::Fedora:
            return std::pair{packages.fedora, QLatin1StringView{"sudo dnf install -y "}};
        case Distro::Arch:
            return std::pair{packages.arch, QLatin1StringView{"sudo pacman -S --needed "}};
        case Distro::Suse:
            return std::pair{packages.suse, QLatin1StringView{"sudo zypper install -y "}};
        case Distro::Alpine:
            return std::pair{packages.alpine, QLatin1StringView{"sudo apk add "}};
        case Distro::Unknown:
            break;
        }
        return std::pair{QLatin1StringView{}, QLatin1StringView{}};
    }()};
    if (!manager.first.isEmpty()) {
        return manager.second + manager.first;
    }
    const bool arm{machine == u"aarch64" || machine == u"arm64"};
    return QString{packages.any}.replace(
        QStringLiteral("{arch}"),
        arm ? QStringLiteral("arm64") : QStringLiteral("x64")
    );
}

} // namespace kode::lsp
