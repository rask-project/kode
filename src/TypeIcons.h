#pragma once

#include <QImage>
#include <QSize>
#include <QString>

namespace kode
{

// The system's icon for files with `extension` (any file's without one), at `size`: by type, the
// file itself never read nor asked about (a cloud folder's files are not downloaded for it).
[[nodiscard]] QImage typeIcon(const QString &extension, QSize size);

} // namespace kode
