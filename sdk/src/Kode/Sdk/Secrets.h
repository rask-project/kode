#pragma once

#include <Kode/Sdk/kodesdk_export.h>

#include <QString>

#include <expected>

namespace kode::sdk
{

// A plugin's secrets (API keys, tokens) in the login Keychain, never in
// Kode's settings (docs/PLUGINS.md, `Secrets`; SDK 1.5): an item per plugin
// and key. A manifest's setting of type "secret" is kept here too. In QML:
// `Plugin.secret(key)`, `Plugin.setSecret(key, value)`.
class KODE_SDK_EXPORT Secrets
{
public:
    // Empty: none stored.
    [[nodiscard]] static std::expected<QString, QString> read(const QString &plugin, const QString &key);
    // An empty value removes it.
    [[nodiscard]] static std::expected<void, QString>
    store(const QString &plugin, const QString &key, const QString &value);
    [[nodiscard]] static std::expected<void, QString> remove(const QString &plugin, const QString &key);
};

} // namespace kode::sdk
