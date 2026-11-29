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

} // namespace kode::format
