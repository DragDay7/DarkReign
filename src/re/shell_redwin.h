#pragma once

#include <cstdint>

namespace dk {

struct GRAPH_CLIP_RECT;
struct REDWIN_WINDOW;
#ifdef DARKREIGN_PORTMASTER
enum class PadAction;
REDWIN_WINDOW* RedwinPadNext(REDWIN_WINDOW* root, REDWIN_WINDOW* current, PadAction direction);
#endif
using RedwinWord = std::uintptr_t;
using RedwinProc = std::intptr_t (*)(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);

void redwinPaletteSet(const void* rgb, int first, int count);
void redwinPaletteUpdate();
void redwinScreenUpdate();
void redwinPaletteChange(const void* rgb, int first, int end);
void redwinPaletteSaveTemp(const void* rgb);
void redwinPaletteRestoreTemp();
void redwinFontKill(int font);
void redwinFontInit(int font, const char* name);
void redwinFontSize(int font, const char* text, int* width, int* height);
void redwinFontDrawClip(int font, int x, int y, const char* text, const GRAPH_CLIP_RECT* clip);
void redwinFontDraw(int font, int x, int y, const char* text);
void redwinDrawPIXL(const void* image, int x, int y, int width, int height, int sx, int sy);
void redwinDrawBox(REDWIN_WINDOW* window, int color);
void redwinDraw(REDWIN_WINDOW* window);
std::intptr_t redwinSendMsg(REDWIN_WINDOW* window, unsigned message, RedwinWord a, RedwinWord b, RedwinWord c, RedwinWord d);
REDWIN_WINDOW* redwinFindWindow(REDWIN_WINDOW* window, int x, int y);
std::intptr_t redwinProcDefault(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);
std::intptr_t redwinProcRECT(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);
std::intptr_t redwinProcBTTN(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);
std::intptr_t redwinProcGRAB(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);
std::intptr_t redwinProcSCRL(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);
std::intptr_t redwinProcTEXT(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);
std::intptr_t redwinProcLIST(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);
std::intptr_t redwinProcSBOX(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);
std::intptr_t redwinProcLBOX(REDWIN_WINDOW*, unsigned, RedwinWord, RedwinWord, RedwinWord, RedwinWord);
int redwinClassInit(std::uint32_t type, RedwinProc proc);
int redwinStartup();
int redwinShutdown();
// The empty native class-list path preserves incoming EAX. Attachment is deferred.
REDWIN_WINDOW* redwinInit(std::uint32_t type, REDWIN_WINDOW* parent, unsigned flags,
                                    int x, int y, int width, int height, RedwinWord a, RedwinWord b, RedwinWord c, RedwinWord d);
// The native body is three bytes and has no decoded direct caller.
int redwinDialogParse(REDWIN_WINDOW* window);
int redwinDialogRun(REDWIN_WINDOW* window);
int redwinEvent();

} // namespace dk
