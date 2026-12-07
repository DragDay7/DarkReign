#include "ini_profile.h"

#include "engine_platform.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <strings.h>

namespace dk::portmaster {
namespace {
struct Setting { std::string key, value; };
struct Section { std::string name; std::vector<Setting> settings; };

bool equal(const std::string& a, const char* b) { return strcasecmp(a.c_str(), b) == 0; }

std::string_view trim(std::string_view text) {
    constexpr std::string_view blanks = " \t\r";
    const auto start = text.find_first_not_of(blanks);
    return start == text.npos ? std::string_view{} :
        text.substr(start, text.find_last_not_of(blanks) - start + 1);
}

std::vector<Section> parse(std::string_view data) {
    std::vector<Section> sections;
    Section* section = nullptr;
    while (!data.empty()) {
        const auto length = data.find('\n');
        const auto line = trim(data.substr(0, length));
        data.remove_prefix(length == data.npos ? data.size() : length + 1);
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[') {
            const auto end = line.find(']');
            if (end == line.npos) continue;
            const auto name = std::string(trim(line.substr(1, end - 1)));
            const auto existing = std::find_if(sections.begin(), sections.end(), [&](const Section& item) {
                return equal(item.name, name.c_str());
            });
            section = existing == sections.end() ? &sections.emplace_back(Section{name, {}}) : &*existing;
        } else if (section) {
            const auto split = line.find('=');
            if (split == line.npos) continue;
            const auto key = std::string(trim(line.substr(0, split)));
            if (key.empty() || std::any_of(section->settings.begin(), section->settings.end(), [&](const Setting& item) {
                return equal(item.key, key.c_str());
            })) continue;
            auto value = trim(line.substr(split + 1));
            if (value.size() >= 2 && value.front() == value.back() &&
                (value.front() == '"' || value.front() == '\''))
                value = value.substr(1, value.size() - 2);
            section->settings.push_back({key, std::string(value)});
        }
    }
    return sections;
}

std::string read(const char* path) {
    auto& platform = EnginePlatform::current();
    std::FILE* file = nullptr;
    try {
        file = platform.open_asset_stream(path);
    } catch (const std::system_error& error) {
        if (error.code() == std::errc::no_such_file_or_directory) return {};
        throw;
    }
    const auto close = [&platform](std::FILE* stream) { platform.close_asset_stream(stream); };
    std::unique_ptr<std::FILE, decltype(close)> owner(file, close);
    std::string data;
    std::array<char, 4096> bytes;
    for (;;) {
        const auto size = std::fread(bytes.data(), 1, bytes.size(), file);
        if (data.size() + size > 4 * 1024 * 1024) throw std::runtime_error("Stock configuration exceeds size limit");
        data.append(bytes.data(), size);
        if (size != bytes.size()) {
            if (std::ferror(file)) throw std::runtime_error("Stock configuration read failed");
            break;
        }
    }
    return data;
}

std::uint32_t write_value(std::string_view value, char* output, std::uint32_t capacity) {
    if (!capacity) return 0;
    const auto count = (std::min)(value.size(), std::size_t{capacity - 1});
    if (count) std::memcpy(output, value.data(), count);
    output[count] = '\0';
    return static_cast<std::uint32_t>(count);
}

std::uint32_t write_names(const std::vector<std::string_view>& names, char* output, std::uint32_t capacity) {
    if (!capacity) return 0;
    output[0] = '\0';
    if (capacity == 1) return 0;
    output[1] = '\0';
    std::uint32_t used = 0;
    for (const auto name : names) {
        const auto remaining = capacity - used;
        if (name.size() >= remaining - 1) {
            write_value(name, output + used, remaining - 1);
            output[capacity - 1] = '\0';
            return capacity - 2;
        }
        used += write_value(name, output + used, remaining) + 1;
        output[used] = '\0';
    }
    return used;
}
} // namespace

std::uint32_t profile_string(const char* section, const char* key, const char* fallback,
                             char* output, std::uint32_t capacity, const char* path) {
    return profile_value(read(path), section, key, fallback, output, capacity);
}

std::uint32_t profile_value(std::string_view data, const char* section, const char* key,
                            const char* fallback, char* output, std::uint32_t capacity) {
    const auto sections = parse(data);
    const Section* selected = nullptr;
    if (section) {
        const auto entry = std::find_if(sections.begin(), sections.end(), [section](const Section& item) {
            return equal(item.name, section);
        });
        if (entry != sections.end()) selected = &*entry;
    }
    if (!section || !key) {
        std::vector<std::string_view> names;
        if (!section) {
            for (const auto& item : sections) names.emplace_back(item.name);
        } else if (selected) {
            for (const auto& item : selected->settings) names.emplace_back(item.key);
        }
        return write_names(names, output, capacity);
    }
    if (selected)
        for (const auto& item : selected->settings)
            if (equal(item.key, key)) return write_value(item.value, output, capacity);
    return write_value(fallback ? fallback : "", output, capacity);
}
} // namespace dk::portmaster
