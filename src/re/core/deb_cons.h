#pragma once

namespace dk {

void DebCons_SetPrompt(const char* text);
void DebCons_GetString();
void DebCons_PutString(const char* text);
void DebCons_Parse();
char* DebCons_GetWord();
int DebCons_GetNumber();
int DebCons_IsEOL();
int DebCons_Console();

} // namespace dk
