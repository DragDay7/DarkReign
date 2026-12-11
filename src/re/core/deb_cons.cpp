#include "core/deb_cons.h"

#include "ai/ai_debug.h"
#include "render/backbuf.h"
#include "core/dk_globals.h"
#include "render/font.h"
#include "render/graph.h"
#include "platform/key.h"
#include "core/tactics.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dk {


namespace {

char console_line_storage[0xC8]{};
inline auto& console_line() noexcept { return console_line_storage; }
std::int32_t console_cursor_storage{};
inline auto& console_cursor() noexcept { return console_cursor_storage; }
char console_word_storage[0xC8]{};
inline auto& console_word() noexcept { return console_word_storage; }
int console_row_storage{};
inline auto& console_row() noexcept { return console_row_storage; }
char console_prompt_storage[10]{};
inline auto& console_prompt() noexcept { return console_prompt_storage; }

void draw_row(const char* text) {
    const int y = 96 + console_row() * 12;
    Graph_BmpFilledBox(Backbuf_GetBackbuffer(), nullptr, nullptr, 32, y, 400, 12, 0);
    for (int column = 0; text[column]; ++column) {
        const char glyph[] = {text[column], 0};
        Font_XPrint(32 + 8 * column, y, glyph, 400, 0, palette_remaps, nullptr, nullptr);
    }
    Graph_PageUpdate();
}

void advance_row() {
    if (console_row() != 17) {
        ++console_row();
        return;
    }
    void* allocation = dk_malloc(sizeof(TILE_BITMAP));
    auto* scratch = static_cast<TILE_BITMAP*>(allocation);
    Graph_BmpCreate(scratch, 400, 216, nullptr);
    Graph_BmpCopy(scratch, nullptr, nullptr, 0, 0, Backbuf_GetBackbuffer(), 32, 108, 400, 204);
    Graph_BmpCopy(Backbuf_GetBackbuffer(), nullptr, nullptr, 32, 96, scratch, 0, 0, 400, 204);
    Graph_BmpFilledBox(Backbuf_GetBackbuffer(), nullptr, nullptr, 32, 300, 400, 12, 0);
    Graph_PageUpdate();
    Graph_BmpDispose(scratch);
    dk_free(&allocation);
}

void draw_prompt(bool insertion_marker) {
    char text[52]{};
    std::size_t length = 0;
    while (length < sizeof(console_prompt()) && console_prompt()[length]) {
        text[length] = console_prompt()[length];
        ++length;
    }
    for (std::size_t i = 0; length < 50 && console_line()[i]; ++i) text[length++] = console_line()[i];
    if (insertion_marker && std::strlen(console_line()) < 50) text[length] = '#';
    draw_row(text);
}

bool numeric_word(const char* text) {
    if (!*text) return false;
    for (; *text; ++text)
        if ((*text < '0' || *text > '9') && *text != '-') return false;
    return true;
}

} // namespace

void DebCons_SetPrompt(const char* text) {
#pragma warning(suppress: 4996)
    std::strncpy(console_prompt(), text, sizeof(console_prompt()));
}

void DebCons_GetString() {
    console_cursor() = 0;
    console_line()[0] = '\0';
    draw_prompt(true);
    for (;;) {
        Tactics_ProcessWinMessages();
        DK_KEY_EVENT event{};
        if (!Key_PeekBufferedKey(&event)) continue;
        Key_GetBufferedKey(&event);
        if (event.key == '\r') break;
        if (event.key >= ' ' && event.key <= '~' && console_cursor() < 0xC6) {
            console_line()[console_cursor()++] = static_cast<char>(event.key);
            console_line()[console_cursor()] = '\0';
            draw_prompt(true);
        } else if (event.key == '\b' && console_cursor() > 0) {
            console_line()[--console_cursor()] = '\0';
            draw_prompt(true);
        }
    }
    draw_prompt(false);
    console_cursor() = 0;
    advance_row();
}

void DebCons_PutString(const char* text) {
    char line[51]{};
#pragma warning(suppress: 4996)
    std::strncpy(line, text, 50);
    draw_row(line);
    advance_row();
}

void DebCons_Parse() {
    const char* const begin = console_line();
    const char* cursor = begin + console_cursor();
    while (*cursor == ' ') ++cursor;
    char* output = console_word();
    if (*cursor == '"') {
        ++cursor;
        while (*cursor && *cursor != '"') *output++ = *cursor++;
        if (*cursor == '"') ++cursor;
    } else {
        while (*cursor && *cursor != ' ') *output++ = *cursor++;
    }
    while (*cursor == ' ') ++cursor;
    console_cursor() = static_cast<std::int32_t>(cursor - begin);
    *output = '\0';
}

char* DebCons_GetWord() {
    return console_word();
}

int DebCons_GetNumber() {
    return std::atoi(console_word());
}

int DebCons_IsEOL() {
    return !*console_word();
}

int DebCons_Console() {
    console_row() = 0;
    for (int row = 0; row < 18; ++row)
        Graph_BmpFilledBox(Backbuf_GetBackbuffer(), nullptr, nullptr, 32, 96 + 12 * row, 400, 12, 0);
    Graph_BmpHollowBox(Backbuf_GetBackbuffer(), nullptr, nullptr, 31, 95, 402, 218, 10);
    DebCons_SetPrompt("> ");
    DebCons_PutString("Debug Console");
    DebCons_PutString("Type exit to exit");
    DebCons_SetPrompt("Console> ");
    DebCons_PutString("");
    for (;;) {
        DebCons_GetString();
        DebCons_Parse();
        const auto* command = DebCons_GetWord();
        if (std::strcmp(command, "exit") == 0 || std::strcmp(command, "bye") == 0) return 1;
        if (std::strcmp(command, "ai") == 0) {
            AIDebug_Debug();
        } else if (std::strcmp(command, "test") == 0) {
            DebCons_SetPrompt("Test> ");
            bool leave_test = false;
            do {
                DebCons_PutString("");
                DebCons_GetString();
                DebCons_Parse();
                while (!DebCons_IsEOL()) {
                    char line[208]{};
                    const auto* token = DebCons_GetWord();
                    if (numeric_word(token)) {
                        std::snprintf(line, sizeof(line), "NUM:[%d]", DebCons_GetNumber());
                    } else {
                        std::snprintf(line, sizeof(line), "STR:[%s]", token);
                        if (std::strcmp(token, "exit") == 0) leave_test = true;
                    }
                    DebCons_PutString(line);
                    DebCons_Parse();
                }
            } while (!leave_test);
        } else if (*command) {
            DebCons_PutString("Command not recognised");
        } else {
            continue;
        }
        DebCons_SetPrompt("Console> ");
        DebCons_PutString("");
    }
}

} // namespace dk
