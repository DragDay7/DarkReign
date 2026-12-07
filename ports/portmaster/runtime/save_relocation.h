#pragma once

#include "legacy_address.h"

#include <span>
#include <vector>

namespace dk::portmaster {

struct SaveBinding {
    LegacyWord reference;
    LegacyWord block_id;
};

enum class Relocation { to_disk, from_disk };

class SaveFieldList {
public:
    explicit SaveFieldList(LegacyAddressSpace& space) : space_(space) {}
    ~SaveFieldList();
    SaveFieldList(const SaveFieldList&) = delete;
    SaveFieldList& operator=(const SaveFieldList&) = delete;
    void add(LegacyWord location);
    std::vector<LegacyWord> locations() const;

private:
    struct Page {
        LegacyWord fields[256];
        LegacyRef<Page> next;
    };
    static_assert(sizeof(Page) == 0x404 && offsetof(Page, next) == 0x400);
    LegacyAddressSpace& space_;
    LegacyRef<Page> head_, tail_;
    std::uint32_t pages_ = 0, bytes_ = 0;
    std::int32_t fields_ = 0;
};

// Only the IDs are serializable. Fields are borrowed slots in registered
// live blocks. Check the complete set before changing any bytes.
void relocate_save_fields(const LegacyAddressSpace& space, std::span<const LegacyWord> fields,
                          std::span<const SaveBinding> bindings, Relocation direction);

} // namespace dk::portmaster
