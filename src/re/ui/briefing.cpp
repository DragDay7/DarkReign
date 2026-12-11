#include "ui/briefing.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cctype>
#include "core/tlog.h"

#include "platform/dk_platform.h"
#include "render/font.h"

#include <cstdio>
#include <cstring>

namespace dk {
namespace {

struct Rule {
    void* text;
    int priority;
    Rule* next;
};
Rule* rules_storage{};
inline auto& rules() noexcept { return rules_storage; }
Rule* last_rule_storage{};
inline auto& last_rule() noexcept { return last_rule_storage; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }


bool read_briefing(const char* filename, const char* mode, std::uint8_t* buffer, int limit, int& count) {
    const auto open = &std::fopen;
    const auto read = &std::fread;
    const auto close = &std::fclose;
    auto* file = open(filename, mode);
    if (!file) return false;
    count = static_cast<int>(read(buffer, 1, limit, file));
    close(file);
    buffer[count] = 0;
    return true;
}

bool double_byte(unsigned ch) { return ch > 0x7F && (ch < 0xA0 || ch > 0xDF); }

const std::uint8_t* find_section(const std::uint8_t* buffer, int count, int section, bool japan) {
    auto* cursor = buffer;
    while (*cursor && cursor - buffer < count - 1) {
        if (*cursor == '\\' && static_cast<unsigned>(cursor[1]) - static_cast<unsigned>(section) == '0') {
            cursor += 2;
            break;
        }
        cursor += (japan && double_byte(*cursor)) ? 2 : 1;
    }
    return *cursor ? cursor : buffer;
}

bool character_class(unsigned character, int mask) {
    return _isctype(character, mask) != 0;
}

void clear_rules() {
    for (auto* rule = rules(); rule;) {
        auto* next = rule->next;
        if (rule->text) dk_free(&rule->text);
        void* allocation = rule;
        dk_free(&allocation);
        rule = next;
    }
    last_rule() = nullptr;
    rules() = nullptr;
}

} // namespace

int brf_loadbriefing_japan(const char* filename, int section, int width, BriefingWidth, BriefingLine emit) {
    std::uint8_t input[20000]{};
    int count{};
    if (!read_briefing(filename, original_data::str_005E8108, input, sizeof(input) - 1, count)) return 0;
    const auto* cursor = find_section(input, count, section, true);
    std::uint8_t paragraph[20002]{};
    std::uint8_t row[1000]{};
    bool done = false;
    for (;;) {
        const auto ch = *cursor;
        if (ch == '\\' || ch < ' ') {
            if (done) return 1;
            if (cursor - input >= count - 1 || (ch == '\\' && cursor[1] >= '0' && cursor[1] <= '9')) {
                done = true;
            } else if (ch == '\\') {
                cursor += 2;
                if (cursor[-1] == 'n') emit(original_data::str_005E810C);
            } else {
                ++cursor;
            }
            continue;
        }
        if (done) return 1;
        int length = 0;
        while (*cursor != '\\' && *cursor >= ' ' && cursor - input < count - 1) {
            const auto byte = *cursor++;
            paragraph[length++] = byte;
            if (double_byte(byte)) paragraph[length++] = *cursor++;
        }
        paragraph[length] = paragraph[length + 1] = 0;
        const auto* remaining = paragraph;
        while (*remaining) {
            Font_MakeRowWidth(0, &remaining, row, sizeof(row), width, 0);
            emit(reinterpret_cast<char*>(row));
        }
    }
}

int brf_loadbriefing_world(const char* filename, int section, int width, BriefingWidth measure, BriefingLine emit) {
    std::uint8_t input[5000]{};
    int count{};
    if (!read_briefing(filename, original_data::str_005E8110, input, sizeof(input) - 1, count)) return 0;
    const auto* cursor = find_section(input, count, section, false);
    char row[160]{};
    int length = 0, pixels = 0, space_index = 0;
    const std::uint8_t* last_space{};
    bool overflow = false, flush = false, ended = false, explicit_break = false, indent = false;
    for (;;) {
        const bool eof = pixels != 0 && (!*cursor || cursor - input >= count);
        if (flush || eof) {
            if (last_space && overflow) {
                row[space_index] = 0;
                cursor = last_space + 1;
                overflow = false;
            } else {
                row[length] = 0;
            }
            if (static_cast<unsigned char>(row[0]) == 0xB7) {
                indent = true;
            } else if (indent) {
                const auto bytes = std::strlen(row) + 1;
                std::memmove(
                    row + 2, row, bytes < 158 ? bytes : 158);
                row[0] = row[1] = ' ';
                if (explicit_break) indent = false;
            }
            emit(row);
            length = pixels = space_index = 0;
            last_space = nullptr;
            flush = false;
            if (explicit_break) {
                while (*cursor == ' ') ++cursor;
                explicit_break = false;
            }
            if (ended || eof) return 1;
        }
        const auto ch = *cursor;
        if (ch == '\n' || ch == '\r') {
            ++cursor;
        } else if (ch == '\\') {
            const auto command = *++cursor;
            ++cursor;
            if (command == 'n') {
                flush = explicit_break = true;
            } else if (command == 's') {
                row[length++] = ' ';
                pixels += measure(' ');
            } else if (command != 'c' && command != 't' && character_class(command, 4)) {
                flush = ended = true;
            }
        } else {
            const int next_width = pixels + measure(ch);
            if (character_class(ch, 8)) {
                last_space = cursor;
                space_index = length;
            }
            if (next_width <= width) {
                row[length++] = static_cast<char>(*cursor++);
                pixels = next_width;
            } else {
                flush = overflow = true;
            }
        }
    }
}

int brf_loadbriefing(const char* filename, int section, int width, BriefingWidth measure, BriefingLine emit) {
    if (!g_latin_fonts && !g_expansion_authorized)
        return brf_loadbriefing_japan(filename, section, width, measure, emit);
    return brf_loadbriefing_world(filename, section, width, measure, emit);
}

void brf_shutdown() {
    clear_rules();
}

void brf_addcustomrule(const char* string, int priority) {
    const auto size = std::strlen(string) + 1;
    log_file() = original_data::str_005E8114;
    log_line() = 0x1A9;
    ::dk::tlog(8, original_data::str_005E813C, priority, string);
    auto* rule = static_cast<Rule*>(dk_malloc(sizeof(Rule)));
    rule->text = dk_malloc(static_cast<std::uint32_t>(size));
    std::memcpy(rule->text, string, size);
    rule->next = nullptr;
    rule->priority = priority;
    if (!rules()) {
        last_rule() = rule;
        rules() = rule;
        return;
    }
    auto* current = rules();
    Rule* prior{};
    while (current && current->priority <= priority) {
        prior = current;
        current = current->next;
    }
    if (current == rules() || !prior) {
        rule->next = rules();
        rules() = rule;
    } else if (!current) {
        last_rule()->next = rule;
        last_rule() = rule;
    } else {
        rule->next = prior->next;
        prior->next = rule;
    }
}

void brf_clearcustomrules() {
    clear_rules();
}

int brf_rulecount() {
    int count = 0;
    for (auto* rule = rules(); rule; rule = rule->next) ++count;
    return count;
}

void brf_enumrules(BriefingRule callback) {
    for (auto* rule = rules(); rule; rule = rule->next) {
        if (!callback(rule->text ? static_cast<const char*>(rule->text) : original_data::str_005E8150, rule->priority))
            return;
    }
}

} // namespace dk
