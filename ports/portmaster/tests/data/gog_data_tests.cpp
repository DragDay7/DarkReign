#include "gog_data.h"
#include "gog_data_detail.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

using namespace dk::portmaster;
using namespace dk::portmaster::detail;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::logic_error(std::string(message));
    }
}

template<class Function>
void refused(Function operation, std::string_view reason, bool actionable = false) {
    try {
        operation();
    } catch (const std::runtime_error& error) {
        const std::string_view message(error.what());
        require(message.find(reason) != std::string_view::npos, message);
        require(!actionable || message.find("darkreign/gamedata/dkreign.exe") != std::string_view::npos,
                message);
        return;
    }
    throw std::logic_error("expected rejection: " + std::string(reason));
}

void sha256_vectors() {
    constexpr std::array inputs{
        std::pair<std::string_view, std::string_view>{
            "", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
        std::pair<std::string_view, std::string_view>{
            "abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        std::pair<std::string_view, std::string_view>{
            "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
    };
    for (const auto& [input, digest] : inputs) {
        require(sha256_hex(std::as_bytes(std::span(input))) == digest, "incorrect SHA-256 vector");
    }
}

void put(std::span<std::byte> file, std::size_t offset, std::uint32_t value, std::size_t width = 4) {
    for (std::size_t i = 0; i < width; ++i) {
        file[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
    }
}

constexpr std::size_t pe_offset = 0x80;
constexpr std::size_t optional = pe_offset + 24;
constexpr std::size_t sections = optional + 96;

auto synthetic_pe() {
    std::array<std::byte, 0x600> file{};
    put(file, 0, 0x5A4D, 2);
    put(file, 0x3C, pe_offset);
    put(file, pe_offset, 0x4550);
    put(file, pe_offset + 4, 0x14C, 2);
    put(file, pe_offset + 6, 2, 2);
    put(file, pe_offset + 20, 96, 2);
    put(file, pe_offset + 22, 2, 2);
    put(file, optional, 0x10B, 2);
    put(file, optional + 28, preferred_base);
    put(file, optional + 56, 0x3000);
    put(file, optional + 60, 0x200);
    put(file, sections + 8, 0x300);
    put(file, sections + 12, 0x1000);
    put(file, sections + 16, 0x200);
    put(file, sections + 20, 0x200);
    put(file, sections + 48, 0x100);
    put(file, sections + 52, 0x2000);
    put(file, sections + 56, 0x200);
    put(file, sections + 60, 0x400);
    file[0x3FF] = std::byte{0x82};
    file[0x4FF] = std::byte{0xA4};
    return file;
}

void pe_bounds() {
    const auto file = synthetic_pe();
    const Pe32 pe(file);
    require(pe.file_bytes(preferred_base + 0x11FF, 1).front() == std::byte{0x82}, "raw-boundary VA");
    require(pe.file_bytes(preferred_base + 0x20FF, 1).front() == std::byte{0xA4}, "virtual-boundary VA");
    constexpr auto va = preferred_base + 0x1000;
    for (const auto& [address, length] : std::array{
             std::pair{va, 0U}, std::pair{va, UINT32_MAX}, std::pair{va + 0x1FF, 2U},
             std::pair{va + 0x200, 1U}, std::pair{va + 0x1100, 1U},
             std::pair{va, 0x1001U}, std::pair{preferred_base - 1, 1U},
             std::pair{preferred_base, 1U}, std::pair{UINT32_MAX, 2U}}) {
        refused([&] { pe.file_bytes(address, length); }, "not fully file-backed");
    }
    refused([&] { Pe32 short_dos(std::span{file}.first<1>()); }, "truncated header");
    refused([&] { Pe32 short_optional(std::span{file}.first<optional + 95>()); }, "optional header");
    refused([&] { Pe32 short_table(std::span{file}.first<sections + 39>()); }, "section table");
    refused([&] { Pe32 short_file(std::span{file}.first<0x5FF>()); }, "section outside");

    const auto invalid_header = [&](std::size_t offset, std::uint32_t value, std::size_t width,
                                    std::string_view reason) {
        auto modified = file;
        put(modified, offset, value, width);
        refused([&] { Pe32 malformed(modified); }, reason);
    };
    invalid_header(0, 0, 2, "DOS signature");
    invalid_header(0x3C, UINT32_MAX, 4, "PE signature");
    invalid_header(pe_offset, 0, 4, "PE signature");
    invalid_header(pe_offset + 4, 0x8664, 2, "i386 executable");
    invalid_header(pe_offset + 6, 97, 2, "section table");
    invalid_header(pe_offset + 22, 0x2002, 2, "i386 executable");
    invalid_header(optional, 0x20B, 2, "non-PE32");
    invalid_header(optional + 28, preferred_base + 0x1000, 4, "preferred image base");
    invalid_header(optional + 56, UINT32_MAX, 4, "image size");
    invalid_header(optional + 60, 0xC0, 4, "section table");
    invalid_header(optional + 92, 1, 4, "data directories");
    invalid_header(sections + 8, UINT32_MAX, 4, "section outside");
    invalid_header(sections + 12, 0x100, 4, "section outside");
    invalid_header(sections + 20, UINT32_MAX, 4, "section outside");
    invalid_header(sections + 20, 0x100, 4, "section outside");
    invalid_header(sections + 52, 0x1100, 4, "overlapping sections");
    invalid_header(sections + 60, 0x300, 4, "overlapping sections");
}

void identity_rejections() {
    const std::filesystem::path path = "portmaster-synthetic-rejected.exe";
    struct Cleanup {
        const std::filesystem::path& path;
        ~Cleanup() { std::error_code ec; std::filesystem::remove(path, ec); }
    };
    // Refuse to overwrite an existing file even in a developer's build directory.
    require(std::filesystem::symlink_status(path).type() == std::filesystem::file_type::not_found,
            "negative-test path already exists");
    const Cleanup cleanup{path};
    refused([&] { GogData::load(path); }, "missing", true);
    const auto write = [&](std::size_t size) {
        std::ofstream stream(path, std::ios::binary);
        const std::vector<char> zeros(size);
        stream.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
        stream.close();
        require(stream.good(), "cannot write synthetic negative-test file");
    };
    write(128);
    refused([&] { GogData::load(path); }, "truncated or wrong-version", true);
    write(gog_size + 1);
    refused([&] { GogData::load(path); }, "wrong-size", true);
    write(gog_size);
    refused([&] { GogData::load(path); }, "SHA-256 mismatch", true);
}

void real_gog(const std::filesystem::path& path) {
    const auto data = GogData::load(path);
    const auto inventory = gog_inventory();
    require(data.table("unknown table").empty(), "unknown table returned data");
    require(data.bytes(inventory.size()).empty(), "invalid inventory index returned data");
    for (std::size_t i = 0; i < inventory.size(); ++i) {
        const auto& [kind, va, size, name] = inventory[i];
        const auto bytes = data.bytes(i);
        require(bytes.size() == size, "loaded range has wrong size");
        const char* label = nullptr;
        switch (kind) {
        case RangeKind::table:
            label = "table";
            require(data.table(name).data() == bytes.data(), "named table does not match its inventory entry");
            break;
        case RangeKind::string:
            label = "string";
            require(bytes.back() == std::byte{0}, "string is not NUL-terminated");
            break;
        case RangeKind::span:
            label = "span";
            break;
        }
        std::cout << label << ' ' << std::hex << std::uppercase << va << std::dec << ' ' << size << ' '
                  << (name.empty() ? "-" : name) << ' ' << sha256_hex(bytes) << '\n';
    }

    // Exercise a genuinely altered and truncated copy without writing any game bytes.
    std::ifstream file(path, std::ios::binary);
    std::vector<std::byte> modified(gog_size);
    require(static_cast<bool>(file.read(reinterpret_cast<char*>(modified.data()),
                                        static_cast<std::streamsize>(modified.size()))),
            "cannot read GOG file for negative identity checks");
    refused([&] { verify_gog_image(std::span{modified}.first(gog_size - 1)); }, "truncated");
    modified.back() ^= std::byte{1};
    refused([&] { verify_gog_image(modified); }, "SHA-256 mismatch");
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc == 1) {
            sha256_vectors();
            pe_bounds();
            identity_rejections();
        } else if (argc == 2) {
            real_gog(argv[1]);
        } else {
            throw std::logic_error("usage: darkreign_portmaster_data_tests [private-gog-exe]");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
