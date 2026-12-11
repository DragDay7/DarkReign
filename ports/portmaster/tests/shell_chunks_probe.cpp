#include "ui/shell_chunks.h"
#include "ui/shell_chunk_records.h"

#include <array>
#include <cstdio>
#include <cstring>

namespace {

constexpr std::uint32_t tlf = 0x2e464c54, rgb3 = 0x52474233, pixl = 0x5049584c;

bool require(bool passed, const char* test) {
    if (!passed) std::fprintf(stderr, "FAIL %s\n", test);
    return passed;
}

bool bounds() {
    using namespace dk::shell_chunk;
    std::array<std::uint8_t, 4> output{};
    const std::array<std::uint8_t, 4> overlap{1, 'Q', 0xff, 0x0f};
    const std::array<std::uint8_t, 3> prior{0, 0xff, 0x0f};
    const std::array<std::uint8_t, 1> missing{1};
    bool pass = require(decompress(overlap, output) == 4 && output == std::array<std::uint8_t, 4>{'Q', 'Q', 'Q', 'Q'},
                        "overlapping LZIII backreference");
    pass &= require(decompress(prior, output) == -1 && decompress(missing, output) == -1 &&
                    decompress(overlap, std::span(output).first(3)) == -1, "invalid LZIII input/output bounds");
    std::array<std::uint8_t, 24> chunks{};
    const auto put = [&](std::size_t offset, auto value) { dk::portmaster::store_word(chunks.data() + offset, value); };
    put(4, 24u);
    put(8, rgb3);
    put(12, 8u);
    put(16, pixl);
    const std::uint8_t* found{};
    pass &= require(!children(chunks, rgb3, found) && !found, "malformed later child invalidates earlier match");
    put(20, 8u);
    pass &= require(children(chunks, rgb3, found) && found == chunks.data() + 8, "valid nested child");
    std::array<std::uint8_t, 44> index{};
    const auto field = [&](std::size_t offset, auto value) { dk::portmaster::store_word(index.data() + offset, value); };
    field(0, index_type);
    field(4, 44u);
    field(8, 1u);
    std::memcpy(index.data() + 12, "full-12-name", 12);
    field(24, tlf);
    field(32, 1u);
    field(36, 4u);
    field(40, 8u);
    std::vector<dk::SHELL_CHUNK_INDEX> records;
    pass &= require(parse_index(index, 5, records) && records.size() == 1 &&
                    name(records.front()) == "full-12-name", "fixed-length index name");
    field(8, 2u);
    pass &= require(!parse_index(index, 5, records), "truncated declared index count");
    field(8, 1u);
    pass &= require(!parse_index(index, 4, records) && records.size() == 1 &&
                    records.front().packed_size == 4, "out-of-range packed span leaves prior directory unchanged");
    return pass;
}

bool stock(const std::filesystem::path& root) {
    using namespace dk;
    portmaster::EnginePlatform platform(root);
    const char* path = "$GAME\\shell\\shell.rli";
    chunkStartup(path);
    const auto file_allocation = platform.memory().allocate(16);
    auto* file = reinterpret_cast<SHELL_CHUNK_FILE*>(platform.memory().resolve(file_allocation.value, 16));
    bool pass = require(chunkFileOpen(file, path) == 1, "bounded legacy file record");
    auto* record = platform.memory().resolve(file_allocation.value, 16);
    const auto open_ref = portmaster::load_word(record + 8);
    pass &= require(open_ref != 0 && portmaster::load_word(record + 12) == 2220, "four-byte cached file reference and extent");
    const auto* raw = reinterpret_cast<const std::uint8_t*>(platform.memory().resolve(open_ref, 2220));
    const auto count = shell_chunk::word(raw + 8);
    if (!require(count == 69, "stock directory count")) return false;

    std::uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned i = 0; i < count; ++i) {
        char name[13]{};
        std::memcpy(name, raw + 12 + i * 32, 12);
        const auto* index = chunkFindIndex(name, tlf);
        void* chunk = chunkLoad(name, tlf, nullptr);
        if (!require(index && chunk, name)) return false;
        const auto* rgb = static_cast<const std::uint8_t*>(chunkFind(chunk, rgb3));
        const auto* image = static_cast<const std::uint8_t*>(chunkFind(chunk, pixl));
        pass &= require(rgb && shell_chunk::word(rgb + 4) == 776 && image, name);
        const auto* bytes = static_cast<const std::uint8_t*>(chunk);
        for (std::size_t n = 0; n < index->size; ++n) hash = (hash ^ bytes[n]) * UINT64_C(1099511628211);
        if (std::strcmp(name, "main") == 0 && image) {
            pass &= require(shell_chunk::word(image + 12) == (480u << 16 | 640u), "stock menu dimensions");
            std::memset(chunk, 0, index->size);
            pass &= require(chunkLoad(name, tlf, chunk) == chunk && chunkFind(chunk, pixl),
                            "existing allocation reused");
        }
        dk_free(&chunk);
    }
    void* short_buffer = dk_malloc(8);
    std::memset(short_buffer, 0x7b, 8);
    const std::array<std::uint8_t, 8> guard{0x7b, 0x7b, 0x7b, 0x7b, 0x7b, 0x7b, 0x7b, 0x7b};
    pass &= require(!chunkLoad("main", tlf, short_buffer) &&
                    !std::memcmp(short_buffer, guard.data(), guard.size()), "short destination remains unchanged");
    dk_free(&short_buffer);
    chunkFileClose(file);
    bool retired = false;
    try { platform.memory().resolve(open_ref, 1); }
    catch (const std::out_of_range&) { retired = true; }
    pass &= require(retired && !portmaster::load_word(record + 8), "closing cache retires reference");
    platform.memory().release(file_allocation);
    chunkShutdown();
    pass &= require(!chunkFindIndex("main", tlf), "shutdown drops archive");
    pass &= require(hash == UINT64_C(0xec807b58648eb76c), "complete decoded stock fingerprint");
    std::printf("%u stock RLI records decoded; FNV64=%016llx\n", count, static_cast<unsigned long long>(hash));
    return pass;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    return bounds() && stock(argv[1]) ? 0 : 1;
}
