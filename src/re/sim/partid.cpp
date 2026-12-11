#include "sim/partid.h"
#include "core/dk_data.h"
#include "core/debug.h"


namespace dk {
namespace {


void assert_handle(const PART_ID* handle, int line, const char* file, const char* expression) {
    if (!handle) ::dk::Debug_Assert(
        line, file, expression);
}

void clear(PART_ID* handle) {
    assert_handle(handle, 0x0E, original_data::str_005CF548, original_data::str_005CF544);
    handle->pointer = nullptr;
    handle->id = -1;
}

bool validate(PART_ID* handle) {
    assert_handle(handle, 0x1E, original_data::str_005CF598, original_data::str_005CF594);
    if (handle->pointer && handle->id == handle->pointer->id) return true;
    clear(handle);
    return false;
}

} // namespace

void PartId_Clear(PART_ID* handle) {
    clear(handle);
}

void PartId_Setup(PART_ID* handle, PART* part) {
    assert_handle(handle, 0x16, original_data::str_005CF570, original_data::str_005CF56C);
    handle->id = part->id;
    handle->pointer = part;
}

int PartId_Valid(PART_ID* handle) {
    return validate(handle);
}

PART* PartId_Ptr(PART_ID* handle) {
    validate(handle);
    return handle->pointer;
}

int PartId_Id(PART_ID* handle) {
    validate(handle);
    return handle->id;
}

} // namespace dk
