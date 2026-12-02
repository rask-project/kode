#include "Secrets.h"

#include <QCoreApplication>

#import <Foundation/Foundation.h>
#import <Security/Security.h>

namespace kode::sdk
{

namespace
{

NSString *serviceOf(const QString &plugin)
{
    return (QStringLiteral("Kode plugin ") + plugin).toNSString();
}

// The item's query: a generic password of the plugin's service, by key.
NSMutableDictionary *queryFor(const QString &plugin, const QString &key)
{
    return [@{
        (__bridge id) kSecClass : (__bridge id) kSecClassGenericPassword,
        (__bridge id) kSecAttrService : serviceOf(plugin),
        (__bridge id) kSecAttrAccount : key.toNSString(),
    } mutableCopy];
}

QString failure(OSStatus status)
{
    const CFStringRef message{SecCopyErrorMessageString(status, nullptr)};
    const QString text{message != nullptr ? QString::fromCFString(message) : QString::number(status)};
    if (message != nullptr) {
        CFRelease(message);
    }
    return QCoreApplication::translate("Secrets", "The Keychain refused it: %1").arg(text);
}

} // namespace

std::expected<QString, QString> Secrets::read(const QString &plugin, const QString &key)
{
    NSMutableDictionary *const query{queryFor(plugin, key)};
    query[(__bridge id) kSecReturnData] = @YES;
    query[(__bridge id) kSecMatchLimit] = (__bridge id) kSecMatchLimitOne;
    CFTypeRef result{nullptr};
    const OSStatus status{SecItemCopyMatching((__bridge CFDictionaryRef) query, &result)};
    if (status == errSecItemNotFound) {
        return QString{};
    }
    if (status != errSecSuccess) {
        return std::unexpected{failure(status)};
    }
    NSData *const data{(__bridge_transfer NSData *) result};
    return QString::fromUtf8(QByteArray::fromNSData(data));
}

std::expected<void, QString> Secrets::store(const QString &plugin, const QString &key, const QString &value)
{
    if (value.isEmpty()) {
        return remove(plugin, key);
    }
    NSData *const data{value.toUtf8().toNSData()};
    NSMutableDictionary *const query{queryFor(plugin, key)};
    const OSStatus updated
    {
        SecItemUpdate((__bridge CFDictionaryRef) query, (__bridge CFDictionaryRef) @{(__bridge id) kSecValueData : data
        })
    };
    if (updated == errSecSuccess) {
        return {};
    }
    if (updated != errSecItemNotFound) {
        return std::unexpected{failure(updated)};
    }
    query[(__bridge id) kSecValueData] = data;
    query[(__bridge id) kSecAttrLabel] = (QStringLiteral("Kode — %1: %2").arg(plugin, key)).toNSString();
    const OSStatus added{SecItemAdd((__bridge CFDictionaryRef) query, nullptr)};
    if (added != errSecSuccess) {
        return std::unexpected{failure(added)};
    }
    return {};
}

std::expected<void, QString> Secrets::remove(const QString &plugin, const QString &key)
{
    const OSStatus status{SecItemDelete((__bridge CFDictionaryRef) queryFor(plugin, key))};
    if (status != errSecSuccess && status != errSecItemNotFound) {
        return std::unexpected{failure(status)};
    }
    return {};
}

} // namespace kode::sdk
