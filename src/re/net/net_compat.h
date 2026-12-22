#pragma once

#include <cstdint>
#include <iosfwd>

namespace dk::net_compat {

inline constexpr std::uint32_t kRevision = 1;
struct Fingerprint { std::uint32_t tables, combined; };
Fingerprint Compute(std::uint32_t revision);
void Initialize();
const Fingerprint& Current();
std::uint32_t RecordCount() noexcept;
void DumpDigests(std::ostream& output);
bool TestEncoding();

} // namespace dk::net_compat
