#include "ui/shell_archive_records.h"
#include "ui/shell_chunk_records.h"
#include "ui/shell_chunks.h"

#include <array>
#include <cstdio>
#include <string>
#include <vector>

namespace {

namespace archive = dk::shell_archive;

bool check(bool condition, const char* name) {
    if (!condition) std::fprintf(stderr, "FAIL %s\n", name);
    return condition;
}

bool bad(std::string_view text) {
    try { archive::parse(text); }
    catch (const std::runtime_error&) { return true; }
    return false;
}

bool test_bounds() {
    constexpr auto record = "[00M]\r\nOne\r\n[0000T]\t\r\nA\r\nB\\n\r\n";
    auto sections = archive::parse(record);
    bool ok = check(sections.size() == 2 && sections[1].parent == 0 &&
                    sections[1].index == 0 && sections[1].text == "\tAB\\n", "CRLF, stock escapes and header tab");
    ok &= check(bad("[00M]\nX\n[0099T]\nBad"), "child outside menu");
    ok &= check(bad("[00M]\nX\n[0000T]\nOne\n[0000T]\nDuplicate"), "duplicate attachment");
    ok &= check(bad("[00M]\nX\nY\n[0000T]\nOne"), "unbound label");
    ok &= check(bad("[00M]\nX\n[000000T]\nOrphan"), "orphan");
    ok &= check(bad("[00M]\nX\n[0000T]\nUnbalanced ]"), "stray delimiter");
    return ok;
}

struct Summary {
    std::uint64_t hash = UINT64_C(14695981039346656037);
    std::vector<dk::portmaster::LegacyWord> owned;
    unsigned menus{}, bodies{}, depth{};
    bool valid = true;

    void append(std::string_view data) {
        for (const unsigned char c : data) hash = (hash ^ c) * UINT64_C(1099511628211);
        hash *= UINT64_C(1099511628211); // terminator
    }
};

void inspect(archive::Node* node, archive::Node* parent, const std::string& path,
             dk::portmaster::LegacyAddressSpace& memory, Summary& result) {
    if (!node || node->parent.get() != parent || path.size() > archive::max_path) {
        result.valid = false;
        return;
    }
    result.owned.push_back(memory.encode(node));
    result.depth = std::max(result.depth, static_cast<unsigned>(path.size() / 2));
    result.append(path);
    if (node->kind == archive::Kind::menu) {
        ++result.menus;
        result.append("M");
        for (int i = 0; i < node->child_count; ++i) {
            const char* label = node->labels[i];
            result.owned.push_back(memory.encode(label));
            result.append(label);
        }
        result.append("");
        for (int i = 0; i < node->child_count; ++i) {
            const std::array<char, 2> pair{static_cast<char>('0' + i / 10), static_cast<char>('0' + i % 10)};
            inspect(archive::child(node, i), node, path + std::string(pair.data(), pair.size()), memory, result);
        }
    } else if (node->kind == archive::Kind::text) {
        ++result.bodies;
        result.append("T");
        const char* body = node->text;
        result.owned.push_back(memory.encode(body));
        result.valid &= node->start >= 0 && node->length > 0 && node->start + node->length <= 76689 &&
                        !archive::child(node, 0);
        result.append(body);
        result.append("");
    } else {
        result.valid = false;
    }
}

bool artwork(dk::portmaster::LegacyAddressSpace& memory) {
    constexpr std::uint32_t assets[]{
        0x0060EF5CU, // shellRun case 27: archive dialog background
        0x0060ECF8U, 0x0060ED00U, 0x0060ED08U, 0x0060ED14U, // cube arrows
        0x0060ED20U, 0x0060ED28U, 0x0060ED30U, 0x0060ED38U,
    };
    bool ok = true;
    dk::chunkStartup("$GAME\\shell\\SHELL.RLI");
    for (const auto va : assets) {
        const auto* name = reinterpret_cast<const char*>(memory.resolve(va, 16));
        void* data = dk::chunkLoad(name, 0x2e464c54u, nullptr);
        ok &= check(data && dk::chunkFind(data, 0x52474233u) && dk::chunkFind(data, 0x5049584cu), name);
        if (va == assets[0] && data) {
            const auto* pixl = static_cast<const std::uint8_t*>(dk::chunkFind(data, 0x5049584cu));
            ok &= check(std::strcmp(name, "archive") == 0 && pixl &&
                        dk::shell_chunk::word(pixl + 12) == (480u << 16 | 640u),
                        "archive background 640x480");
        }
        dk::dk_free(&data);
    }
    dk::chunkShutdown();
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        bool ok = test_bounds();
        dk::portmaster::EnginePlatform platform(argv[1]);
        auto& memory = platform.memory();
        archive::Owner root(archive::load("$GAME\\shell\\ARCHIVE.TXT"), &archive::destroy);
        Summary summary;
        inspect(root.get(), nullptr, "00", memory, summary);
        const auto* live = root.get();
        ok &= check(summary.valid && live->child_count == 5 && !archive::child(root.get(), 5) &&
                    summary.menus == 9 && summary.bodies == 61 && summary.depth == 4 &&
                    summary.hash == UINT64_C(0x8b6eab819cf95410), "stock hierarchy and full text fingerprint");
        root.reset();
        for (const auto word : summary.owned) {
            try {
                memory.resolve(word, 1);
                ok &= check(false, "owned tree allocation still resolves after destruction");
            } catch (const std::out_of_range&) {}
        }
        ok &= artwork(memory);
        std::printf("stock archive: menus=%u text=%u depth=%u owned=%zu FNV64=%016llx; artwork associations checked\n",
                    summary.menus, summary.bodies, summary.depth, summary.owned.size(),
                    static_cast<unsigned long long>(summary.hash));
        return ok ? 0 : 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
