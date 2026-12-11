#pragma once

namespace dk {

void getargs(const char* filename, int* count, char** words, int capacity);
void freeargs(int count, char** words);

} // namespace dk
