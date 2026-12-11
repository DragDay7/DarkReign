#include "sim/buildid.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/tlog.h"


namespace dk {
namespace {


void assert_handle(const BUILD_ID* handle, int line, const char* file, const char* expression) {
    if (!handle) ::dk::Debug_Assert(
        line, file, expression);
}

void clear(BUILD_ID* handle) {
    assert_handle(handle, 0x0F, original_data::str_005E2E88, original_data::str_005E2E84);
    handle->pointer = nullptr;
    handle->id = -1;
}

bool validate(BUILD_ID* handle) {
    assert_handle(handle, 0x2B, original_data::str_005E2F1C, original_data::str_005E2F18);
    if (handle->pointer && handle->id == handle->pointer->id && handle->id != -1) return true;
    clear(handle);
    return false;
}

} // namespace

void BuildId_Clear(BUILD_ID* handle) {
    clear(handle);
}

void BuildId_Setup(BUILD_ID* handle, BUILDING* building) {
    assert_handle(handle, 0x17, original_data::str_005E2EB0, original_data::str_005E2EAC);
    if (building) {
        if (building->id != -1) {
            handle->id = building->id;
            handle->pointer = building;
            return;
        }
        ::dk::g_trace_file = original_data::str_005E2ED4;
        ::dk::g_trace_line = 0x21;
        const auto* name = building->type->description;
        ::dk::tlog(2, original_data::str_005E2EF8, name);
        ::dk::Debug_CallStackDump();
    }
    clear(handle);
}

int BuildId_Valid(BUILD_ID* handle) {
    return validate(handle);
}

BUILDING* BuildId_Ptr(BUILD_ID* handle) {
    validate(handle);
    return handle->pointer;
}

int BuildId_Id(BUILD_ID* handle) {
    validate(handle);
    return handle->id;
}

} // namespace dk
