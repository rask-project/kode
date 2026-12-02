#include "PluginIndex.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVersionNumber>

#include <monocypher-ed25519.h>

#include <optional>

using namespace Qt::StringLiterals;

namespace kode::plugins
{

namespace
{

constexpr qsizetype signatureSize{64};
constexpr qsizetype keySize{32};

QString tr(const char *text)
{
    return QCoreApplication::translate("PluginIndex", text);
}

// HTTPS, or HTTP to this Mac (a test's server).
bool secure(const QUrl &url)
{
    const bool local{url.host() == u"127.0.0.1"_s || url.host() == u"localhost"_s};
    return url.isValid() && (url.scheme() == u"https"_s || (url.scheme() == u"http"_s && local));
}

// A release of the index, if well made and for SDK major.minor.
std::optional<Release> readRelease(const QJsonObject &object, qint32 sdkMajor, qint32 sdkMinor)
{
    static const QRegularExpression hex{u"^[0-9a-f]{64}$"_s};
    const QStringList sdk{object.value(u"sdk"_s).toString().split(u'.')};
    Release release{
        .url = QUrl{object.value(u"url"_s).toString()},
        .version = object.value(u"version"_s).toString(),
        .sha256 = object.value(u"sha256"_s).toString().toLatin1(),
        .size = object.value(u"size"_s).toInteger(),
    };
    const bool made{
        sdk.size() == 2 && secure(release.url) && !release.version.isEmpty() &&
        hex.match(QString::fromLatin1(release.sha256)).hasMatch() && release.size > 0
    };
    if (!made || sdk.at(0).toInt() != sdkMajor || sdk.at(1).toInt() > sdkMinor) {
        return std::nullopt;
    }
    return release;
}

std::optional<Listed> readPlugin(const QJsonObject &object, qint32 sdkMajor, qint32 sdkMinor)
{
    static const QRegularExpression id{u"^[a-z0-9][a-z0-9-]*$"_s};
    Listed listed{
        .id = object.value(u"id"_s).toString(),
        .name = object.value(u"name"_s).toString(),
        .description = object.value(u"description"_s).toString(),
        .repository = object.value(u"repository"_s).toString(),
        .icon = object.value(u"icon"_s).toString(),
        .release = {},
    };
    if (!id.match(listed.id).hasMatch() || listed.name.isEmpty()) {
        return std::nullopt;
    }
    // Not braces: a QJsonArray of one array.
    const QJsonArray releases(object.value(u"releases"_s).toArray());
    for (const auto &value : releases) {
        std::optional<Release> release{readRelease(value.toObject(), sdkMajor, sdkMinor)};
        if (release && (listed.release.version.isEmpty() || newer(release->version, listed.release.version))) {
            listed.release = std::move(*release);
        }
    }
    if (listed.release.version.isEmpty()) {
        return std::nullopt;
    }
    return listed;
}

} // namespace

bool signedBy(const QByteArray &message, const QByteArray &signature, const QByteArray &publicKey)
{
    const QByteArray rawSignature{QByteArray::fromBase64(signature.trimmed())};
    const QByteArray rawKey{QByteArray::fromBase64(publicKey.trimmed())};
    if (rawSignature.size() != signatureSize || rawKey.size() != keySize) {
        return false;
    }
    return crypto_ed25519_check(
               reinterpret_cast<const quint8 *>(rawSignature.constData()),
               reinterpret_cast<const quint8 *>(rawKey.constData()),
               reinterpret_cast<const quint8 *>(message.constData()),
               static_cast<std::size_t>(message.size())
           ) == 0;
}

std::expected<QList<Listed>, QString> readIndex(
    const QByteArray &json,
    const QByteArray &signature,
    const QByteArray &publicKey,
    qint32 sdkMajor,
    qint32 sdkMinor
)
{
    if (!signedBy(json, signature, publicKey)) {
        return std::unexpected{tr("The plugins' list is not signed by Kode's makers.")};
    }
    const QJsonDocument document{QJsonDocument::fromJson(json)};
    if (!document.isObject()) {
        return std::unexpected{tr("The plugins' list cannot be read.")};
    }
    QList<Listed> plugins;
    const QJsonArray listed(document.object().value(u"plugins"_s).toArray());
    for (const auto &value : listed) {
        if (std::optional<Listed> listed{readPlugin(value.toObject(), sdkMajor, sdkMinor)}) {
            plugins.emplace_back(std::move(*listed));
        }
    }
    return plugins;
}

bool newer(const QString &version, const QString &than)
{
    return QVersionNumber::compare(QVersionNumber::fromString(version), QVersionNumber::fromString(than)) > 0;
}

} // namespace kode::plugins
