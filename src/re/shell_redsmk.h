#pragma once

#include <cstdint>

namespace dk {

struct REDWIN_WINDOW;
using RedSmkWord = std::uintptr_t;

void radfree(void* memory);
std::intptr_t redsmkProcANIM(REDWIN_WINDOW* window, unsigned message, RedSmkWord a, RedSmkWord b, RedSmkWord c, RedSmkWord d);
void redsmkShutdown();
int redsmkStartup();
REDWIN_WINDOW* redsmkInit(REDWIN_WINDOW* window, RedSmkWord a, RedSmkWord b, RedSmkWord c, RedSmkWord d,
                         RedSmkWord e, RedSmkWord f, RedSmkWord g, RedSmkWord h, RedSmkWord i);
void redsmkDirectSmackToBuffer_Intro(void* pixels, int pitch, int height, void* context);
void redsmkDirectSmackToBuffer(void* pixels, int pitch, int height, void* context);
void redsmkDirectSmackDoFrame(void* pixels, int pitch, int height, void* context);
void redsmkPlayMovie(const char* filename, int x, int y);
void redsmkPlayMenuTransition(const char* filename);
int redsmkPlayIntro(const char* filename);

} // namespace dk
