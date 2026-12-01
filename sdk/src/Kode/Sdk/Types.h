#pragma once

#include <QString>

// The SDK's plain values. Frozen for SDK 1: a field added is SDK 2.
namespace kode::sdk
{

// Characters [position, position + count) of a document replaced by `text`.
struct Edit {
    qint64 position{0};
    qint64 count{0};
    QString text;
};

// A file or folder, here or on a host.
struct FileEntry {
    static constexpr quint64 Folder{1U};
    static constexpr quint64 Exists{2U};

    [[nodiscard]] bool folder() const noexcept { return (flags & Folder) != 0U; }
    [[nodiscard]] bool exists() const noexcept { return (flags & Exists) != 0U; }

    QString name;
    // -1 for a folder, or when the host does not tell.
    qint64 size{-1};
    quint64 flags{0};
};

} // namespace kode::sdk
