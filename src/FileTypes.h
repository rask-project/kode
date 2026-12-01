#pragma once

#include <QString>

namespace kode
{

// Whether the system knows `fileName`'s extension as a type that is not text (PDF, images, archives…).
[[nodiscard]] bool isKnownNonTextType(const QString &fileName);

// Whether `fileName`'s extension names a type the system knows as `type` or one conforming to it (public.image…).
[[nodiscard]] bool conformsToType(const QString &fileName, const QString &type);

} // namespace kode
