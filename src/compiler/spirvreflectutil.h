#ifndef SPIRVREFLECTUTIL_H
#define SPIRVREFLECTUTIL_H

#include <QByteArray>
#include <QString>

#include <cstdint>

namespace SpirvReflectUtil {
// Human-readable descriptor bindings / push constants (empty if reflection fails).
QString describeBindings(const QByteArray &spirv);
// Number of bindings the module needs in `set` (highest binding index + 1), or 0 if none / unparsable.
int bindingCountInSet(const QByteArray &spirv, uint32_t set);
} // namespace SpirvReflectUtil

#endif
