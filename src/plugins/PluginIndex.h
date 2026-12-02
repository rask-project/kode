#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

#include <expected>

namespace kode::plugins
{

// A plugin's release in the index (docs/PLUGINS.md, "The registry").
struct Release {
    QUrl url;
    QString version;
    // Lowercase hex.
    QByteArray sha256;
    qint64 size{0};
};

// A plugin of the index, with its newest release for this Kode's SDK.
struct Listed {
    QString id;
    QString name;
    QString description;
    QString repository;
    QString icon;
    Release release;
};

// `signature` (base64) is `publicKey`'s (base64, Ed25519) over `message`.
[[nodiscard]] bool signedBy(const QByteArray &message, const QByteArray &signature, const QByteArray &publicKey);

// `json` checked against its `signature` with `publicKey` (both base64): its
// plugins, each with its newest release for SDK `sdkMajor`.`sdkMinor` (those
// with none left out); else why not.
[[nodiscard]] std::expected<QList<Listed>, QString> readIndex(
    const QByteArray &json,
    const QByteArray &signature,
    const QByteArray &publicKey,
    qint32 sdkMajor,
    qint32 sdkMinor
);

// `version` comes after `than` (numbers by dots).
[[nodiscard]] bool newer(const QString &version, const QString &than);

} // namespace kode::plugins
