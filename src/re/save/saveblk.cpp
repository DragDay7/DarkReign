#include "save/saveblk.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "save/save.h"
#include "core/tlog.h"

#include "core/dk_globals.h"

#include <bit>
#include <cstring>
#include <initializer_list>
#include <unordered_set>

namespace dk {
namespace {

using Node = SAVE_BLOCK_NODE;

constexpr std::uint32_t index_mask = 0x000FFFFFU;
constexpr std::uint32_t type_mask = 0x0FF00000U;
constexpr std::uint32_t tagged_id = 0xF0000000U;
constexpr std::uint32_t color_mask = 0xC0000000U;
constexpr std::uint32_t node_red = 0x40000000U;
constexpr std::uint32_t no_payload = 0x20000000U;

int depth_storage{};
inline auto& depth() noexcept { return depth_storage; }
std::uint32_t node_bytes_storage{};
inline auto& node_bytes() noexcept { return node_bytes_storage; }
std::uint32_t local_bytes_storage{};
inline auto& local_bytes() noexcept { return local_bytes_storage; }
std::uint32_t global_bytes_storage{};
inline auto& global_bytes() noexcept { return global_bytes_storage; }
int count_storage{};
inline auto& count() noexcept { return count_storage; }
int global_count_storage{};
inline auto& global_count() noexcept { return global_count_storage; }
std::uint32_t collisions_storage{};
inline auto& collisions() noexcept { return collisions_storage; }
Node* local_head_storage{};
inline auto& local_head() noexcept { return local_head_storage; }
Node* local_tail_storage{};
inline auto& local_tail() noexcept { return local_tail_storage; }
Node* global_head_storage{};
inline auto& global_head() noexcept { return global_head_storage; }
Node* global_tail_storage{};
inline auto& global_tail() noexcept { return global_tail_storage; }
inline auto& tree() noexcept { return save_block_tree; }
inline auto& leaf() noexcept { return save_block_leaf; }
std::uint32_t insertions_storage{};
inline auto& insertions() noexcept { return insertions_storage; }
int maximum_depth_storage{};
inline auto& maximum_depth() noexcept { return maximum_depth_storage; }
Node* cursor_storage{};
inline auto& cursor() noexcept { return cursor_storage; }
std::uint32_t reserved_id_storage{};
inline auto& reserved_id() noexcept { return reserved_id_storage; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }


template<class... Args>
void trace(int level, int line, const char* file, const char* format, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(level, format, args...);
}

void require(bool valid, int line, const char* file, const char* expression) {
    if (!valid) ::dk::Debug_Assert(
        line, file, expression);
}

std::uintptr_t address_bits(const void* address) {
    return reinterpret_cast<std::uintptr_t>(address);
}

std::uintptr_t by_address(const Node* node) { return address_bits(node->address); }
std::uintptr_t by_id(const Node* node) { return node->id & index_mask; }

Node* allocate(int line, const char* file, const char* expression) {
    auto* result = static_cast<Node*>(dk_malloc(sizeof(Node)));
    require(result != nullptr, line, file, expression);
    return result;
}

void free_node(Node*& node) {
    void* allocation = node;
    dk_free(&allocation);
    node = nullptr;
}

Node* unlink(Node*& head, Node*& tail) {
    auto* node = head;
    head = node->next;
    if (node == tail) tail = nullptr;
    --count();
    return node;
}

void append(Node*& head, Node*& tail, Node* node) {
    node->next = nullptr;
    if (tail) tail->next = node;
    tail = node;
    if (!head) head = node;
}

Node* search(std::uintptr_t key, std::uintptr_t (*key_of)(const Node*)) {
    for (auto* node = tree(); node != leaf();) {
        const auto current = key_of(node);
        if (key == current) return node;
        node = key < current ? node->left : node->right;
    }
    return nullptr;
}

void blacken(Node* node) { node->descriptor &= ~color_mask; }
void redden(Node* node) { node->descriptor = (node->descriptor & ~color_mask) | node_red; }
bool is_red(const Node* node) { return (node->descriptor & color_mask) != 0; }

template<class Key>
Node*& branch(Node* node, std::uintptr_t key, Key key_of) {
    return key < key_of(node) ? node->left : node->right;
}

template<class Key>
Node* rotate(const Node* key, Node* parent, Key key_of) {
    const auto value = key_of(key);
    auto& link = branch(parent, value, key_of);
    auto* child = link;
    Node* pivot;
    if (value < key_of(child)) {
        pivot = child->left;
        child->left = pivot->right;
        pivot->right = child;
    } else {
        pivot = child->right;
        child->right = pivot->left;
        pivot->left = child;
    }
    link = pivot;
    return pivot;
}

template<class Key>
Node* split(const Node* key, Node* great, Node* grand, Node* parent, Node* current, Key key_of) {
    redden(current);
    blacken(current->left);
    blacken(current->right);
    if (is_red(parent)) {
        redden(grand);
        const auto value = key_of(key);
        if ((key_of(parent) > value) != (key_of(grand) > value)) rotate(key, grand, key_of);
        current = rotate(key, great, key_of);
        blacken(current);
    }
    blacken(tree()->right);
    return current;
}

template<bool Address>
Node* insert(Node* node) {
    const auto key_of = Address ? by_address : by_id;
    const auto key = key_of(node);
    blacken(node);
    auto* current = tree();
    auto* parent = current;
    auto* grand = current;
    Node* great{};
    do {
        great = grand;
        grand = parent;
        parent = current;
        if constexpr (Address) {
            if (key == by_address(current)) {
                trace(0x80, 0xD1, original_data::str_005E3070, original_data::str_005E3094);
                return nullptr;
            }
        }
        current = branch(parent, key, key_of);
        if (is_red(current->left) && is_red(current->right)) {
            // Loaded blocks have new heap addresses. Rotating by address here,
            // as the original does, can break the ordering of the ID index.
            current = split(node, great, grand, parent, current, key_of);
        }
    } while (current != leaf());
    node->left = leaf();
    node->right = leaf();
    branch(parent, key, key_of) = node;
    if constexpr (Address) split(node, great, grand, parent, node, by_address);
    else SaveBlock_SplitId(node, great, grand, parent, node);
    ++insertions();
    return node;
}

std::uint32_t load_slot(const void* slot) {
    std::uint32_t value{};
    std::memcpy(&value, slot, sizeof(value));
    return value;
}

void store_slot(void* slot, std::uint32_t value) { std::memcpy(slot, &value, sizeof(value)); }

int id_type(std::uint32_t id) {
    return std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(id >> 20));
}

const char* type_name(int type) {
    return ::dk::Save_Types(type);
}

void enter_depth() {
    ++depth();
    if (maximum_depth() < depth()) maximum_depth() = depth();
}

void init_sentinel(Node* node, Node* child) {
    *node = {};
    node->left = child;
    node->right = child;
    node->id = tagged_id | 0x09A00000U;
}

} // namespace

void SaveBlock_NodeDel() {
    auto* node = unlink(local_head(), local_tail());
    free_node(node);
}

Node* SaveBlock_NodeUnlink() {
    return local_head() ? unlink(local_head(), local_tail()) : nullptr;
}

void SaveBlock_NodeDelGlobal() {
    auto* node = unlink(global_head(), global_tail());
    free_node(node);
}

void SaveBlock_Init() {
    reserved_id() = 0x80002;
    local_head() = nullptr;
    local_tail() = nullptr;
    global_head() = nullptr;
    global_tail() = nullptr;
    count() = 0;
    global_count() = 0;
    node_bytes() = 0;
    local_bytes() = 0;
    global_bytes() = 0;
    collisions() = 0;
    leaf() = allocate(0x57, original_data::str_005E2FA8, original_data::str_005E2FA0);
    init_sentinel(leaf(), leaf());
    tree() = allocate(0x62, original_data::str_005E2FD8, original_data::str_005E2FCC);
    init_sentinel(tree(), leaf());
}

void SaveBlock_Shutdown() {
    while (local_head()) SaveBlock_NodeDel();
    while (global_head()) SaveBlock_NodeDelGlobal();
    free_node(leaf());
    free_node(tree());
    if (count()) trace(1, 0x7D, original_data::str_005E2FFC, original_data::str_005E3020, count());
}

Node* SaveBlock_NodeNew() {
    return allocate(0x85, original_data::str_005E304C, original_data::str_005E3048);
}

Node* SaveBlock_Rotate(const Node* key, Node* parent) {
    return rotate(key, parent, by_address);
}

void SaveBlock_Split(const Node* key, Node* great, Node* grand, Node* parent, Node* current) {
    split(key, great, grand, parent, current, by_address);
}

Node* SaveBlock_Insert(Node* node) {
    return insert<true>(node);
}

Node* SaveBlock_RotateId(const Node* key, Node* parent) {
    return rotate(key, parent, by_id);
}

void SaveBlock_SplitId(const Node* key, Node* great, Node* grand, Node* parent, Node* current) {
    redden(current);
    blacken(current->left);
    blacken(current->right);
    if (is_red(parent)) {
        redden(grand);
        const auto value = by_id(key);
        if ((by_id(parent) > value) != (by_id(grand) > value)) SaveBlock_RotateId(key, grand);
        blacken(SaveBlock_RotateId(key, great));
    }
    blacken(tree()->right);
}

Node* SaveBlock_InsertId(Node* node) {
    return insert<false>(node);
}

void SaveBlock_InsertGlobals() {
    trace(0x80, 0x143, original_data::str_005E30A8, original_data::str_005E30CC);
    for (auto* node = global_head(); node; node = node->next) SaveBlock_InsertId(node);
}

Node* SaveBlock_Search(const void* address) {
    return search(address_bits(address), by_address);
}

std::uint32_t SaveBlock_ReferenceID(const void* address) {
    const auto* node = address ? SaveBlock_Search(address) : nullptr;
    return node ? node->id & index_mask : 0;
}

std::uint32_t SaveBlock_ReferenceID(const void* address, unsigned type) {
    const auto* node = address ? SaveBlock_Search(address) : nullptr;
    return node && ((node->id & type_mask) >> 20) == type ? node->id & index_mask : 0;
}

void* SaveBlock_ResolveReference(std::uint32_t id, unsigned type) {
    if (!id || id > index_mask) return nullptr;
    const auto* node = search(id, by_id);
    return node && ((node->id & type_mask) >> 20) == type ? node->address : nullptr;
}

void SaveBlock_NodeAddGlobal(Node* node) {
    if (global_tail()) global_tail()->next = node;
    global_tail() = node;
    node->next = nullptr;
    if (!global_head()) global_head() = node;
    ++global_count();
    ++count();
    if (!(save_mode() & 4U)) SaveBlock_Insert(node);
    global_bytes() += node->descriptor & no_payload ? 0x10 : (node->descriptor & index_mask) + 0x14;
}

void SaveBlock_NodeAdd(Node* node) {
    append(local_head(), local_tail(), node);
    ++count();
    if (!(save_mode() & 4U)) SaveBlock_Insert(node);
    require(count() < 0x100000, 0x1B7, original_data::str_005E30F8, original_data::str_005E30E0);
    local_bytes() += (node->descriptor & index_mask) + 0x14;
    node_bytes() += sizeof(Node);
}

void SaveBlock_NodeAddId(Node* node) {
    append(local_head(), local_tail(), node);
    ++count();
    SaveBlock_InsertId(node);
    require(count() < 0x100000, 0x1CD, original_data::str_005E3134, original_data::str_005E311C);
    local_bytes() += node->descriptor & index_mask;
    node_bytes() += sizeof(Node);
}

void SaveBlock_FindPtr(void* slot, const void*) {
    const auto address = load_slot(slot);
    if (!address) {
        store_slot(slot, tagged_id);
    } else if ((address & tagged_id) == tagged_id) {
        const int type = id_type(address);
        const auto* name = type_name(type);
        trace(1, 0x221, original_data::str_005E3158, original_data::str_005E317C, load_slot(slot), type, name);
    } else if (const auto* node = search(address, by_address)) {
        store_slot(slot, node->id);
    } else {
        trace(1, 0x233, original_data::str_005E31A8, original_data::str_005E31CC, load_slot(slot));
    }
}

void SaveBlock_FindId(void* slot, const void*) {
    const auto id = load_slot(slot);
    if ((id & tagged_id) != tagged_id) {
        trace(1, 0x281, original_data::str_005E31E8, original_data::str_005E320C, id);
        return;
    }
    const auto key = id & index_mask;
    if (!key) {
        store_slot(slot, 0);
        return;
    }
    const auto* node = search(key, by_id);
    if (!node) {
        const int type = id_type(load_slot(slot));
        const auto* name = type_name(type);
        trace(1, 0x296, original_data::str_005E3284, original_data::str_005E32A8, load_slot(slot), type, name);
        return;
    }
    const auto current = load_slot(slot);
    if ((current ^ node->id) & type_mask) {
        const int passed = id_type(current);
        const int stored = id_type(node->id);
        const auto* passed_name = type_name(passed);
        const auto* stored_name = type_name(stored);
        trace(1, 0x290, original_data::str_005E322C, original_data::str_005E3250, load_slot(slot), stored, stored_name, passed, passed_name);
    }
    const auto address = address_bits(node->address);
    if (address <= UINT32_MAX) store_slot(slot, static_cast<std::uint32_t>(address));
}

Node* SaveBlock_FirstGlobal() {
    return cursor() = global_head();
}

Node* SaveBlock_First() {
    return cursor() = local_head();
}

Node* SaveBlock_Next() {
    return cursor() = cursor()->next;
}

int SaveBlock_Globals() {
    return global_count();
}

int SaveBlock_Count() {
    return count();
}

void SaveBlock_Discard() {
    // Load-side enumeration can register one allocation through several owners.
    std::unordered_set<void*> released;
    while (local_head()) {
        auto* node = unlink(local_head(), local_tail());
        if (released.insert(node->address).second) dk_free(&node->address);
        free_node(node);
    }
}

void SaveBlock_GetDepth(const Node* node) {
    enter_depth();
    if (node && node != leaf()) {
        SaveBlock_GetDepth(node->left);
        SaveBlock_GetDepth(node->right);
    }
    --depth();
}

void SaveBlock_AssignIds() {
    std::uint32_t id = 1;
    for (auto* head : {global_head(), local_head()}) {
        for (auto* node = head; node; node = node->next) {
            require(id <= index_mask, 0x1B7, original_data::str_005E30F8, original_data::str_005E30E0);
            node->id = tagged_id | (node->descriptor & type_mask) | id++;
        }
    }
}

std::uint32_t SaveBlock_TotalSize() {
    return local_bytes() + global_bytes();
}

void SaveBlock_Stats() {
    trace(0x80, 0x340, original_data::str_005E3334, original_data::str_005E3358, count(), node_bytes(), local_bytes() + global_bytes());
    if (collisions()) trace(1, 0x342, original_data::str_005E3384, original_data::str_005E33A8, collisions());
    depth() = 0;
    maximum_depth() = 0;
    SaveBlock_GetDepth(tree()->right);
    const int right = maximum_depth();
    depth() = 0;
    maximum_depth() = 0;
    SaveBlock_GetDepth(tree()->left);
    trace(0x80, 0x34D, original_data::str_005E33C0, original_data::str_005E33E4, maximum_depth(), right);
}

} // namespace dk
