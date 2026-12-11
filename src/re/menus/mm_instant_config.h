#pragma once

#include "menus/mm_instant_entry.h"

#include <cstddef>
#include <cstdio>

namespace dk::mm_instant {

struct ConfigNode {
    const std::uintptr_t* vtable;
    ConfigNode* next;
    ConfigNode* child;
    ConfigNode* parent;
    String key;
    String value;
    String default_value;
};

struct ConfigTree {
    const std::uintptr_t* vtable;
    ConfigNode* head;
    std::uint32_t count;
    ConfigNode* current;
};

struct ConfigFile {
    ConfigTree tree;
    String path;
    char* line;
    char* cursor;
    char* token;
    std::FILE* stream;
};

char* ConfigNextToken(ConfigFile*, void*);
void ConfigLoadFile(ConfigTree*, void*);
void ConfigSaveFile(ConfigTree*, void*);
int ConfigSaveBranch(ConfigFile*, void*, std::FILE* stream, ConfigNode*, int depth);
void FormatInterfaceString(String& target, unsigned max_length, const char* format, ...);
void ConfigPush(ConfigTree*, void*, const char* key);
void ConfigPop(ConfigTree*, void*);
ConfigNode* ConfigFind(ConfigTree*, void*, const char* key);
void ConfigReadInt(ConfigTree*, void*, const char* key, int* value);
void ConfigWriteInt(ConfigTree*, void*, const char* key, const int* value);
void ConfigReadString(ConfigTree*, void*, const char* key, String* value);
void ConfigWriteString(ConfigTree*, void*, const char* key, const String* value);
void DestroyConfigTreeNodes(ConfigTree*);
ConfigNode* DeleteConfigNode(ConfigNode*, void*, unsigned flags);

} // namespace dk::mm_instant
