#include "menus/mm_instant_config.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "menus/mm_instant_io.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "platform/dk_platform.h"

#include <cstdarg>
#include <cstring>

namespace dk::mm_instant {
namespace {

inline unsigned& string_quantum() noexcept { return ::dk::g_string_allocation_quantum; }


ConfigNode* delete_node(ConfigNode* node, void*, unsigned flags) {
    DestroyString(&node->default_value);
    DestroyString(&node->value);
    DestroyString(&node->key);
    if (flags & 1U) DeleteObject(node);
    return node;
}

void assign_text(String& target, const char* source) {
    String assigned;
    AssignString(&target, nullptr, &assigned, source);
    DestroyString(&assigned);
}

ConfigNode* make_node(const char* key) {
    static const std::uintptr_t table[]{reinterpret_cast<std::uintptr_t>(&delete_node)};
    auto* node = static_cast<ConfigNode*>(AllocateObject(sizeof(ConfigNode)));
    *node = {table, nullptr, nullptr, nullptr, {}, {}, {}};
    assign_text(node->key, key);
    return node;
}

void link_node(ConfigTree* tree, ConfigNode* node) {
    node->parent = tree->current;
    if (!tree->current) {
        node->next = tree->head;
        tree->head = node;
    } else {
        auto** link = &tree->current->child;
        while (*link) link = &(*link)->next;
        *link = node;
    }
    ++tree->count;
}

ConfigNode* insert(ConfigTree* tree, const char* key) {
    auto* node = make_node(key);
    link_node(tree, node);
    return node;
}

void assign(String& target, const String& source) {
    String assigned;
    AssignStringObject(&target, nullptr, &assigned, &source);
    DestroyString(&assigned);
}

} // namespace

// 005A0620 grows but does not shrink the destination string allocation.
void FormatInterfaceString(String& target, unsigned max_length, const char* format, ...) {
    auto* buffer = static_cast<char*>(AllocateObject(max_length + 1U));
    std::va_list arguments;
    va_start(arguments, format);
    target.length = static_cast<unsigned>(FormatDesktopText(buffer, format, arguments));
    va_end(arguments);
    const unsigned quantum = string_quantum();
    const unsigned capacity = (target.length + quantum + 1U) / quantum * quantum;
    if (target.capacity < capacity) {
        target.capacity = capacity;
        if (target.data) DeleteObject(target.data);
        target.data = static_cast<char*>(AllocateObject(capacity));
    }
    std::memcpy(target.data, buffer, target.length + 1U);
    DeleteObject(buffer);
}

namespace {

void destroy_branch(ConfigNode* node) {
    while (node) {
        auto* next = node->next;
        destroy_branch(node->child);
        delete_node(node, nullptr, 1);
        node = next;
    }
}

bool same_value(const String& value, const String& default_value) {
    if (!value.data || !default_value.data) return value.data == default_value.data;
    return value.length == default_value.length &&
           ::_strnicmp(value.data, default_value.data, value.length) == 0;
}

} // namespace

char* ConfigNextToken(ConfigFile* config, void*) {
    for (;;) {
        auto* out = config->token;
        *out = '\0';
        auto*& cursor = config->cursor;
        if (!*cursor) {
            const auto* line = ReadDesktopConfigLine(config->line, 0x1FE, config->stream);
            cursor = config->line;
            if (!line) return nullptr;
            continue;
        }
        while (*cursor && std::isspace(static_cast<signed char>(*cursor))) ++cursor;
        switch (*cursor) {
        case '"':
            // The pinned quote branch tests the opening quote again without advancing.
            return nullptr;
        case '(':
        case ')':
            *out++ = *cursor++;
            break;
        default:
            while (*cursor && !std::isspace(static_cast<signed char>(*cursor))) *out++ = *cursor++;
            break;
        }
        *out = '\0';
        if (out != config->token) return config->token;
    }
}

void ConfigLoadFile(ConfigTree* tree, void*) {
    auto* config = reinterpret_cast<ConfigFile*>(tree);
    tree->current = nullptr;
    config->stream = OpenDesktopConfig(config->path.data, original_data::str_00612B58);
    if (!config->stream) return;
    config->line = static_cast<char*>(AllocateObject(0x200));
    config->token = static_cast<char*>(AllocateObject(0x100));
    config->line[0] = *original_data::str_00612B5C;
    config->cursor = config->line;
    while (const auto* key = ConfigNextToken(config, nullptr)) {
        if (*key == ')') {
            ConfigPop(tree, nullptr);
        } else if (*key == '(') {
            break;
        } else {
            auto* node = make_node(key);
            ConfigNextToken(config, nullptr);
            if (*config->token == '(') {
                link_node(tree, node);
                tree->current = node;
            } else if (*config->token == '=') {
                ConfigNextToken(config, nullptr);
                if (::_stricmp(config->token, original_data::str_00612B60)) {
                    assign_text(node->value, config->token);
                }
                link_node(tree, node);
            } else {
                delete_node(node, nullptr, 1);
            }
        }
    }
    DeleteObject(config->line);
    DeleteObject(config->token);
    CloseDesktopConfig(config->stream);
    tree->current = nullptr;
}

int ConfigSaveBranch(ConfigFile* config, void*, std::FILE* stream, ConfigNode* node, int depth) {
    int count = 0;
    const int indent = depth * 2;
    for (; node; node = node->next) {
        if (node->child) {
            if (!count) std::fputs(original_data::str_00612B68, stream);
            ++count;
            std::fprintf(stream, original_data::str_00612B70, indent, original_data::str_00612B6C, node->key.data);
            if (ConfigSaveBranch(config, nullptr, stream, node->child, depth + 1)) {
                std::fprintf(stream, original_data::str_00612B7C, indent, original_data::str_00612B78);
            } else {
                std::fputs(original_data::str_00612B84, stream);
            }
        } else if (!same_value(node->value, node->default_value)) {
            if (!count) std::fputs(original_data::str_00612B88, stream);
            ++count;
            for (std::uint32_t i = 0; i < node->value.length; ++i) {
                if (node->value.data[i] == ' ') node->value.data[i] = '_';
            }
            const auto key_length = static_cast<int>(node->key.length);
            std::fprintf(stream, original_data::str_00612B94, indent, original_data::str_00612B90, node->key.data,
                           23 - key_length - indent, original_data::str_00612B8C, node->value.data);
        }
    }
    return count;
}

void ConfigSaveFile(ConfigTree* tree, void*) {
    auto* config = reinterpret_cast<ConfigFile*>(tree);
    auto* stream = OpenDesktopConfig(config->path.data, original_data::str_00612BA4);
    config->token = static_cast<char*>(AllocateObject(0x200));
    ConfigSaveBranch(config, nullptr, stream, tree->head, 0);
    DeleteObject(config->token);
    CloseDesktopConfig(stream);
}

ConfigNode* ConfigFind(ConfigTree* tree, void*, const char* key) {
    for (auto* node = tree->current ? tree->current->child : tree->head; node; node = node->next) {
        const auto& name = node->key;
        if (!name.data) {
            if (!key) return node;
        } else if (key) {
            const auto length = std::strlen(key);
            if (name.length == length &&
                ::_strnicmp(name.data, key, length) == 0) {
                return node;
            }
        }
    }
    return nullptr;
}

void ConfigPush(ConfigTree* tree, void*, const char* key) {
    if (auto* node = ConfigFind(tree, nullptr, key)) {
        tree->current = node;
        return;
    }
    if (!tree->current) tree->current = tree->head;
    tree->current = insert(tree, key);
}

void ConfigPop(ConfigTree* tree, void*) {
    if (tree->current) tree->current = tree->current->parent;
}

void ConfigReadInt(ConfigTree* tree, void*, const char* key, int* value) {
    if (auto* node = ConfigFind(tree, nullptr, key)) {
        FormatInterfaceString(node->default_value, 0x14, original_data::str_00612BAC, *value);
        *value = std::atoi(node->value.data);
    } else {
        auto* created = insert(tree, key);
        FormatInterfaceString(created->value, 0x14, original_data::str_00612BA8, *value);
        assign(created->default_value, created->value);
    }
}

void ConfigWriteInt(ConfigTree* tree, void*, const char* key, const int* value) {
    auto* node = ConfigFind(tree, nullptr, key);
    if (!node) node = insert(tree, key);
    FormatInterfaceString(node->value, 0x14, original_data::str_00612BB0, *value);
}

void ConfigReadString(ConfigTree* tree, void*, const char* key, String* value) {
    if (auto* node = ConfigFind(tree, nullptr, key)) {
        assign(node->default_value, *value);
        assign(*value, node->value);
    } else {
        auto* created = insert(tree, key);
        assign(created->value, *value);
        assign(created->default_value, created->value);
    }
}

void ConfigWriteString(ConfigTree* tree, void*, const char* key, const String* value) {
    auto* node = ConfigFind(tree, nullptr, key);
    if (!node) node = insert(tree, key);
    assign(node->value, *value);
}

void DestroyConfigTreeNodes(ConfigTree* tree) {
    destroy_branch(tree->head);
}

ConfigNode* DeleteConfigNode(ConfigNode* node, void*, unsigned flags) {
    return delete_node(node, nullptr, flags);
}

} // namespace dk::mm_instant
