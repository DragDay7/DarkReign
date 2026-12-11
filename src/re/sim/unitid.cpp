#include "sim/unitid.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/tlog.h"


namespace dk {
namespace {


void assert_handle(const UNIT_ID* handle, int line, const char* file, const char* expression) {
    if (!handle) ::dk::Debug_Assert(
        line, file, expression);
}

void clear(UNIT_ID* handle) {
    assert_handle(handle, 0x0E, original_data::str_005CF848, original_data::str_005CF844);
    handle->pointer = nullptr;
    handle->id = -1;
}

bool validate(UNIT_ID* handle) {
    assert_handle(handle, 0x2B, original_data::str_005CF8E0, original_data::str_005CF8DC);
    if (handle->pointer && handle->id == handle->pointer->id && handle->id != -1) return true;
    clear(handle);
    return false;
}

} // namespace

void UnitId_Clear(UNIT_ID* handle) {
    clear(handle);
}

void UnitId_Setup(UNIT_ID* handle, UNIT* unit) {
    assert_handle(handle, 0x16, original_data::str_005CF870, original_data::str_005CF86C);
    if (unit) {
        if (unit->id != -1) {
            handle->id = unit->id;
            handle->pointer = unit;
            return;
        }
        ::dk::g_trace_file = original_data::str_005CF894;
        ::dk::g_trace_line = 0x21;
        const auto* name = unit->type->description;
        ::dk::tlog(2, original_data::str_005CF8B8, name);
        ::dk::Debug_CallStackDump();
    }
    clear(handle);
}

int UnitId_Valid(UNIT_ID* handle) {
    return validate(handle);
}

UNIT* UnitId_Ptr(UNIT_ID* handle) {
    validate(handle);
    return handle->pointer;
}

int UnitId_Id(UNIT_ID* handle) {
    validate(handle);
    return handle->id;
}

} // namespace dk
