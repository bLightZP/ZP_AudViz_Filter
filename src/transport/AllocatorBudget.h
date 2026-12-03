#pragma once
#include <dshow.h>
#include <cstdint>
namespace zp {
// Bounds on negotiated allocator properties, checked before SetProperties and
// Commit. These are allocation guards, not measured process/driver footprints.
inline bool AllocatorFits(const ALLOCATOR_PROPERTIES& p, bool video = false) noexcept {
    if (p.cBuffers <= 0 || p.cBuffers > (video ? 16 : 64) || p.cbBuffer <= 0 ||
        p.cbBuffer > (video ? 40 : 16) * 1024 * 1024 || p.cbAlign <= 0 || p.cbAlign > 65536 ||
        p.cbPrefix < 0 || p.cbPrefix > 1024 * 1024)
        return false;
    const auto alignment = static_cast<std::uint64_t>(p.cbAlign);
    const auto bytes =
        (static_cast<std::uint64_t>(p.cbBuffer) + p.cbPrefix + alignment - 1) / alignment * alignment;
    return bytes * p.cBuffers <= (video ? 128ull : 64ull) * 1024 * 1024;
}
} // namespace zp
