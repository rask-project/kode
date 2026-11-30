#pragma once

#include <QStringList>

namespace kode
{

// The monospaced font families installed, by name (the system's hidden ones, starting with '.', left out).
// Asked of CoreText alone: Qt's font database would load every family to tell.
[[nodiscard]] QStringList monospacedFontFamilies();

} // namespace kode
