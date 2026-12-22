#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace dk {
struct PROJECTILE;
struct WEAPON_TYPE;
struct ORDER;
}

namespace dk::world_sync {

using Digest = std::uint64_t;

struct Snapshot {
    std::array<Digest, 7> domains;
    Digest world;
};

bool Capture(Snapshot& out, std::string& error);

enum class Stage : std::uint8_t { initial = 0, dispatch = 2 };
struct Summary { std::uint32_t round, cycle; Digest hash; };
struct Sample {
    Stage stage;
    std::uint32_t round, cycle;
    Snapshot snapshot;
    Digest commands;
};

void Begin(std::uint32_t first_round, bool diagnostic = false);
void Observe(Stage);
void RecordOrder(const ORDER&);
Summary Seal();
bool SealRound(std::uint32_t round, Summary& summary);
bool Compare(Summary local, Summary remote, int slot, int team);
bool DumpMismatch(int slot, int team, Summary local, Summary remote,
                  std::uint32_t legacy_crc, bool legacy_only);
Summary LastSealed() noexcept;
bool Diagnostic() noexcept;
void End() noexcept;
bool Active() noexcept;
bool Healthy() noexcept;
const std::string& LastError() noexcept;
void SetSink(void (*)(const Sample&));
void SetTimingSink(void (*)(std::uint64_t nanoseconds));

// Internal read-only views gathered by the owners of the active lists.
struct WaveView {
    struct Node { std::int16_t lane; std::uint32_t x, y; };
    const PROJECTILE* projectile;
    std::uint32_t speed, x, y;
    std::int32_t remaining;
    std::uint32_t dx, dy;
    std::int16_t spacing;
    std::uint8_t active_nodes, node_count;
    std::array<Node, 255> nodes;
};

struct VortexView {
    const PROJECTILE* projectile;
    std::int32_t x, y, remaining;
    float maximum_scale, scale;
};

int WeaponIndex(const WEAPON_TYPE*) noexcept;
void CollectWaves(std::vector<WaveView>&);
void CollectVortices(std::vector<VortexView>&);

class Writer {
public:
    void U8(std::uint8_t value);
    void U16(std::uint16_t value);
    void U32(std::uint32_t value);
    void U64(std::uint64_t value);
    void F32(float value);
    void F64(double value);
    void Bytes(std::span<const std::byte> bytes);
    Digest Value() const noexcept;

private:
    Digest value_ = 14695981039346656037ull;
};

} // namespace dk::world_sync
