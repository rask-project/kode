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

// SDK 1.6: what a plugin shows on a document's lines (git's changes and
// blame), each kind set as a whole and moved by edits until set again.

// Lines line..line + count - 1 changed against a base (git's index).
struct LineMark {
    static constexpr quint64 Added{1U};
    static constexpr quint64 Changed{2U};
    // Lines were removed just above `line` (count ignored).
    static constexpr quint64 RemovedAbove{4U};
    // Lines were removed just below `line`, the last (count ignored).
    static constexpr quint64 RemovedBelow{8U};
    // SDK 1.7: lines in conflict (git's markers), in the error color.
    static constexpr quint64 Conflict{16U};

    qint64 line{0};
    qint64 count{1};
    quint64 kind{Changed};
};

// What lines share (a commit): the text shown after the caret's line, the
// gutter column's text and color bar ("#rrggbb", "#aarrggbb"; empty:
// none), and the plugin's key for it.
struct LineLabel {
    QString key;
    QString annotation;
    QString column;
    QString color;
};

// Lines line..line + count - 1 show `labels[label]`.
struct LabelRun {
    qint64 line{0};
    qint64 count{1};
    qint64 label{0};
};

// Lines line..line + count - 1 tinted ("#aarrggbb").
struct LineBand {
    qint64 line{0};
    qint64 count{1};
    QString color;
};

// A button above a line ("Accept Current Change"), tinted by `color`
// ("#rrggbb"; empty: the text's); a click tells the plugin its line and
// `key` (DocumentRef::actionTriggered()).
struct LineAction {
    QString key;
    QString text;
    QString color;
    qint64 line{0};
};

// Lines before..before + beforeCount - 1 of a text became after..after +
// afterCount - 1 of another (a count of 0: lines inserted or removed there).
struct LineChange {
    qint64 before{0};
    qint64 beforeCount{0};
    qint64 after{0};
    qint64 afterCount{0};
};

// A file in the sidebar's tree: a letter after its name and its color
// ("#rrggbb"), or dimmed; the folders above it get a dot in its color.
struct FileDecoration {
    static constexpr quint64 Dimmed{1U};

    // Under the folder decorated, '/' between its parts.
    QString path;
    QString letter;
    QString color;
    quint64 flags{0U};
};

// SDK 1.8: a problem a plugin found in a file (a build's error), from
// line:column to endLine:endColumn (0-based; columns in UTF-16 code units,
// as QString's; an end before the start: to the line's end).
struct Problem {
    // The Language Server Protocol's severities.
    static constexpr qint64 Error{1};
    static constexpr qint64 Warning{2};
    static constexpr qint64 Information{3};
    static constexpr qint64 Hint{4};

    QString message;
    // The check or error's code, and its page ("https://…"); empty: none.
    QString code;
    QString link;
    qint64 line{0};
    qint64 column{0};
    qint64 endLine{-1};
    qint64 endColumn{-1};
    qint64 severity{Error};
};

} // namespace kode::sdk
