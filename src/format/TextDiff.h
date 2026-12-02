#pragma once

#include "TextDocument.h"

#include <QList>
#include <QStringView>

namespace kode::format
{

// The changes that make `before` into `after`, by position in `before`,
// sorted and apart: the lines that differ (Myers' diff), each run of them
// narrowed to the characters that differ. Past `maxEdits` line edits, what
// lies between the common first and last lines is one change.
[[nodiscard]] QList<TextDocument::Change> textDiff(QStringView before, QStringView after, qsizetype maxEdits = 1000);

// Lines before..before + beforeCount - 1 of a text became after..after +
// afterCount - 1 of another (a count of 0: an insertion or a removal there).
struct LineChange {
    qsizetype before{0};
    qsizetype beforeCount{0};
    qsizetype after{0};
    qsizetype afterCount{0};
};

// The runs of lines that differ, as textDiff() finds them, in order; a line
// differs by its text, its '\n' included.
[[nodiscard]] QList<LineChange> lineDiff(QStringView before, QStringView after, qsizetype maxEdits = 1000);

} // namespace kode::format
