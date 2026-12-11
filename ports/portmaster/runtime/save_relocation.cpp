#include "save_relocation.h"

#include "save/save_pointer_format.h"
#include "save/saveptr_storage.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <set>
#include <utility>
#include <vector>

namespace dk::portmaster {

SaveFieldList::~SaveFieldList() {
    while (head_) {
        const auto page = head_;
        head_ = space_.get(page)->next;
        space_.release({page.value});
    }
}

void SaveFieldList::add(LegacyWord location) {
    if (!location || fields_ == std::numeric_limits<std::int32_t>::max())
        throw std::invalid_argument("Invalid save pointer collection field");
    space_.resolve(location, legacy_word_bytes);
    const auto allocate = [this] {
        const LegacyRef<Page> page{space_.allocate(sizeof(Page)).value};
        std::construct_at(space_.get(page));
        return page;
    };
    saveptr_storage::append(head_, tail_, pages_, bytes_, fields_, location, allocate,
                            [this](LegacyRef<Page> page) { return space_.get(page); });
}

std::vector<LegacyWord> SaveFieldList::locations() const {
    std::vector<LegacyWord> result;
    result.reserve(fields_);
    for (auto page = head_; page; page = space_.get(page)->next) {
        const auto& entries = space_.get(page)->fields;
        const auto remaining = static_cast<std::size_t>(fields_) - result.size();
        result.insert(result.end(), entries, entries + (std::min)(std::size(entries), remaining));
    }
    return result;
}

void relocate_save_fields(const LegacyAddressSpace& space, std::span<const LegacyWord> fields,
                          std::span<const SaveBinding> bindings, Relocation direction) {
    using namespace save_pointer_format;
    std::map<LegacyWord, LegacyWord> by_reference;
    std::map<LegacyWord, SaveBinding> by_index;
    for (const auto& binding : bindings) {
        if (!binding.reference || !tagged(binding.block_id) || !index(binding.block_id) ||
            !by_reference.emplace(binding.reference, binding.block_id).second ||
            !by_index.emplace(index(binding.block_id), binding).second)
            throw std::invalid_argument("Invalid or duplicate save block binding");
        space.resolve(binding.reference, 1);
    }

    std::set<LegacyWord> visited;
    std::vector<std::pair<std::byte*, LegacyWord>> pending;
    pending.reserve(fields.size());
    for (const auto field : fields) {
        if (!field) throw std::invalid_argument("Null save field location");
        const auto [position, inserted] = visited.insert(field);
        if (!inserted) continue;
        const auto next = std::next(position);
        if ((next != visited.end() && *next - field < legacy_word_bytes) ||
            (position != visited.begin() && field - *std::prev(position) < legacy_word_bytes))
            throw std::invalid_argument("Overlapping save field locations");
        auto* slot = space.resolve(field, legacy_word_bytes);
        const auto value = load_word(slot);
        if (direction == Relocation::to_disk) {
            const auto entry = by_reference.find(value);
            if (value && entry == by_reference.end())
                throw std::runtime_error("Unregistered live save reference");
            pending.emplace_back(slot, value ? entry->second : tag);
        } else {
            if (!tagged(value)) throw std::runtime_error("Untagged save reference");
            const auto entry = by_index.find(index(value));
            if (value != tag &&
                (entry == by_index.end() || !same_type(value, entry->second.block_id)))
                throw std::runtime_error("Unregistered or mismatched save block ID");
            pending.emplace_back(slot, value == tag ? 0 : entry->second.reference);
        }
    }
    for (auto [slot, word] : pending) store_word(slot, word);
}

} // namespace dk::portmaster
