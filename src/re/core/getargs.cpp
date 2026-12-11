#include "core/getargs.h"

#include "platform/dk_platform.h"
#include "core/debug.h"
#include "core/tlog.h"

#include <cstdio>
#include <cstring>

namespace dk {


namespace {

using Scan = int (*)(TlogFile*, const char*, ...);
using Close = int (*)(TlogFile*);

Scan scan_file() {
    return &std::fscanf;
}

Close close_file() {
    return &std::fclose;
}

bool file_eof(TlogFile* file) {
    return std::feof(file) != 0;
}

} // namespace

void getargs(const char* filename, int* count, char** words, int capacity) {
    *count = 0;
    auto* stream = FOPEN(filename, "r");
    if (!stream) return;
    char word[128]{};
    const auto scan = scan_file();
    int loaded = 0;
    for (int scanned = scan(stream, "%127s", word); !(file_eof(stream) && scanned == 0) && loaded < capacity;
         scanned = scan(stream, "%127s", word)) {
        words[loaded++] = Debug_ReleaseStrdup(word);
    }
    close_file()(stream);
    *count = loaded;
}

void freeargs(int count, char** words) {
    for (int i = 0; i < count; ++i) {
        void* word = words[i];
        Debug_ReleaseFree(&word);
        words[i] = nullptr;
    }
}

} // namespace dk
