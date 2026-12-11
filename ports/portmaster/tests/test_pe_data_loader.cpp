#include "core/dk_data.h"
#include "core/dk_pe32_loader.h"

#include <bit>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace data = dk::original_data;

bool Check(bool condition, std::string_view message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}

bool Reject(const fs::path& path, std::string_view diagnostic) {
    std::string error;
    return Check(!data::LoadFromExecutable(path.c_str(), error), "Invalid executable was accepted") &&
        Check(error.find(diagnostic) != std::string::npos, error);
}

bool CheckRejection(const fs::path& scratch, const fs::path& owned) {
    bool ok = Reject(scratch / "missing.exe", "Cannot open");
    const auto wrong_size = scratch / "wrong-size.exe";
    std::ofstream(wrong_size, std::ios::binary).put('x');
    ok &= Reject(wrong_size, "Wrong executable size");

    const auto corrupt = scratch / "corrupt.exe";
    fs::copy_file(owned, corrupt);
    {
        std::fstream file(corrupt, std::ios::binary | std::ios::in | std::ios::out);
        const auto first = file.get();
        file.seekp(0);
        file.put(static_cast<char>(static_cast<unsigned char>(first) ^ 1U));
        if (!file) return Check(false, "Could not create same-size corrupted executable");
    }
    return ok & Reject(corrupt, "SHA-256 mismatch");
}

template<typename T>
bool Read(const data::Pe32Image& image, std::uint32_t va, T& result) {
    return Check(image.ReadBytes(va, &result, sizeof(result)), "Pinned table read failed");
}

bool MatchesString(const data::Pe32Image& image, std::uint32_t va, const char* text) {
    if (!va) return text == nullptr;
    const auto expected = image.ReadCString(va);
    return text && expected.data() && expected == text;
}

template<std::size_t N>
bool CheckNames(const data::Pe32Image& image, const std::array<const char*, N>& names, std::uint32_t va) {
    std::array<std::uint32_t, N> addresses{};
    if (!Read(image, va, addresses)) return false;
    for (std::size_t i = 0; i < N; ++i) {
        if (!MatchesString(image, addresses[i], names[i])) return false;
    }
    return true;
}

bool CheckTables(const data::Pe32Image& image) {
    std::array<std::uint32_t, 1024> cosines{};
    bool ok = Read(image, 0x005DA270, cosines) &&
        Check(cosines == std::bit_cast<decltype(cosines)>(data::geom_cosines), "Cosine table differs");
    std::array<std::uint32_t, 256> crc{};
    ok &= Read(image, 0x005C89A8, crc) && Check(crc == data::crc32_table, "CRC32 table differs");
    ok &= Check(CheckNames(image, data::shell_labels, 0x0060C5D8), "Shell labels differ");
    ok &= Check(CheckNames(image, data::order_names, 0x005FBC48), "Order names differ");

    struct BitmapWire { std::uint32_t name; std::uint16_t w, h; std::int32_t other; };
    static_assert(sizeof(BitmapWire) == 12);
    std::array<BitmapWire, 29> bitmaps{};
    ok &= Read(image, 0x005D076C, bitmaps);
    const auto& engine_bitmaps = data::RuntimeIgiBitmapDefinitions();
    for (std::size_t i = 0; i < bitmaps.size(); ++i) {
        const auto& stock = bitmaps[i];
        const auto matches = [&](const data::IgiBitmapRecord& actual) {
            return MatchesString(image, stock.name, actual.name) &&
                stock.w == actual.width && stock.h == actual.height && stock.other == actual.other;
        };
        ok &= Check(matches(data::igi_bitmap_records[i]), "IGI bitmap table differs");
        ok &= Check(matches(engine_bitmaps[i]), "Engine IGI bitmap definitions are stale");
    }

    struct SaveTypeWire { std::uint32_t name, stride, written, read; };
    static_assert(sizeof(SaveTypeWire) == 16);
    std::array<SaveTypeWire, 154> saves{};
    ok &= Read(image, 0x005ED740, saves);
    const auto& engine_saves = data::RuntimeSaveTypeCounts();
    for (std::size_t i = 0; i < saves.size(); ++i) {
        const auto& stock = saves[i];
        const auto matches = [&](const data::SaveType& actual) {
            return MatchesString(image, stock.name, actual.name) && stock.stride == actual.stride &&
                stock.written == actual.written && stock.read == actual.read;
        };
        ok &= Check(matches(data::save_types[i]), "Save type table differs");
        ok &= Check(matches(engine_saves[i]), "Engine save type counts are stale");
    }
    std::uint32_t magic{};
    ok &= Read(image, 0x005CF654, magic) &&
        Check(magic != 0 && data::RuntimePackMagic() == magic, "Engine pack header magic is stale");
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: test_pe_data_loader <owned dkreign.exe>\n";
        return 2;
    }
    auto scratch = (fs::temp_directory_path() / "darkreign-pe32-XXXXXX").string();
    if (!mkdtemp(scratch.data())) return 1;
    bool ok = false;
    try {
        ok = CheckRejection(scratch, argv[1]);
        std::string error;
        data::Pe32Image image;
        if (!image.Load(argv[1], error) || !data::LoadFromExecutable(argv[1], error)) {
            ok = Check(false, error);
        } else {
            ok &= CheckTables(image);
        }
    } catch (const std::exception& error) {
        ok = Check(false, error.what());
    }
    fs::remove_all(scratch);
    return ok ? 0 : 1;
}
