#pragma once

#include <QList>
#include <QString>

// How a line looks when Kode presents it (a Presenter's answer): Markdown's
// live preview. Plain values, read by Kode while it lays the line out. New
// in SDK 1.1; frozen with it.
namespace kode::sdk
{

struct LineLook {
    // Styles of a span of the line (its UTF-16 columns), combined.
    // Takes no room: syntax off the caret's line (`**`, a link's URL).
    static constexpr quint32 Hidden{1U << 0U};
    // Keeps its room, not drawn: what a mark covers (a list's `-`, `[ ]`).
    static constexpr quint32 Concealed{1U << 1U};
    // Syntax: faint where it shows (on the caret's line, Hidden and Concealed show as this).
    static constexpr quint32 Marker{1U << 2U};
    static constexpr quint32 Bold{1U << 3U};
    static constexpr quint32 Italic{1U << 4U};
    static constexpr quint32 Strikethrough{1U << 5U};
    static constexpr quint32 Underline{1U << 6U};
    // Inline code: on a band.
    static constexpr quint32 Code{1U << 7U};
    // In the accent color, underlined; ⌘click opens its target (`targets`).
    static constexpr quint32 Link{1U << 8U};
    // On a highlighter's band (`==text==`).
    static constexpr quint32 Highlight{1U << 9U};
    static constexpr quint32 Math{1U << 10U};
    // Faint, not syntax: HTML, comments, a reference's definition.
    static constexpr quint32 Faint{1U << 11U};
    static constexpr quint32 Superscript{1U << 12U};
    static constexpr quint32 Subscript{1U << 13U};
    // A key cap (<kbd>): framed.
    static constexpr quint32 Key{1U << 14U};

    // The line as a whole (`block`).
    // In a code block, on its band; the highlighting kept.
    static constexpr quint32 CodeBlock{1U << 0U};
    // A horizontal rule across, its text hidden.
    static constexpr quint32 Rule{1U << 1U};
    // A table's row: a line under it (TableTop: over it too).
    static constexpr quint32 TableRow{1U << 2U};
    static constexpr quint32 TableTop{1U << 3U};
    // The row of a table's header: the line under it stronger.
    static constexpr quint32 TableHeader{1U << 4U};
    // Its images centered (HTML's align="center").
    static constexpr quint32 Centered{1U << 5U};
    // No room unless the caret is on it (a table's delimiter row).
    static constexpr quint32 Collapsed{1U << 6U};
    // Shown as typed with the line above whenever a caret is on either: a
    // block written over several lines (a diagram, display math), its
    // first line without it. SDK 1.9.
    static constexpr quint32 Joined{1U << 7U};

    struct Span {
        qint32 start{0};
        qint32 length{0};
        quint32 style{0};
        friend bool operator==(const Span &, const Span &) = default;
    };

    // Drawn over the line, at its columns.
    struct Mark {
        // A bullet in the middle of [start, start + length) (`level` 0: filled, else a ring).
        static constexpr quint32 Bullet{1U};
        // A checkbox over [start, start + length); a click puts `replacement` there.
        static constexpr quint32 Task{2U};
        static constexpr quint32 DoneTask{3U};
        // A quote's bar at `start`.
        static constexpr quint32 QuoteBar{4U};
        // A table's column edge in the middle of `start`'s character.
        static constexpr quint32 TableEdge{5U};

        QString replacement;
        quint32 kind{0};
        qint32 start{0};
        qint32 length{0};
        qint32 level{0};
        friend bool operator==(const Mark &, const Mark &) = default;
    };

    // `columns` of room added after the character at `column` (a table's cells aligned).
    struct Pad {
        qint32 column{0};
        qint32 columns{0};
        friend bool operator==(const Pad &, const Pad &) = default;
    };

    // What ⌘click on [start, start + length) opens (a Link's).
    struct Target {
        QString target;
        qint32 start{0};
        qint32 length{0};
        friend bool operator==(const Target &, const Target &) = default;
    };

    // An image shown under the line's text (in its place when none of it
    // shows); a click on it puts the caret at `start`.
    struct Image {
        // A file:// URL (no other is shown).
        QString source;
        qint32 start{0};
        qint32 length{0};
        // Its size in points; 0: from the image (the other one's ratio kept), at most the view's width.
        qint32 width{0};
        qint32 height{0};
        friend bool operator==(const Image &, const Image &) = default;
    };

    QList<Span> spans;
    QList<Mark> marks;
    QList<Pad> pads;
    QList<Target> targets;
    QList<Image> images;
    quint32 block{0};
    // 1–6: a heading's level, larger; 0: none.
    qint32 heading{0};

    [[nodiscard]] bool isEmpty() const noexcept
    {
        return spans.isEmpty() && marks.isEmpty() && pads.isEmpty() && images.isEmpty() && block == 0U && heading == 0;
    }
    friend bool operator==(const LineLook &, const LineLook &) = default;
};

} // namespace kode::sdk
