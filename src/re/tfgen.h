#pragma once

namespace dk {

struct TextfileParser;

int Textfile_LoadGeneral(const char* filename, int packed);
int Textfile_InterpretGeneral(TextfileParser* parser);

} // namespace dk
