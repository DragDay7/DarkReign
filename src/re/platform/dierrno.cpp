#include "platform/dierrno.h"
#include "core/dk_data.h"

#include "platform/dk_platform.h"

namespace dk {
namespace {


} // namespace

const char* distrerror(std::uint32_t result) {
    switch (result) {
    case 0x00000000U: return original_data::str_005E25E8;
    case 0x00000001U: return original_data::str_005E2618;
    case 0x00000002U: return original_data::str_005E26E8;
    case 0x8000000AU: return original_data::str_005E2E38;
    case 0x80004001U: return original_data::str_005E2B34;
    case 0x80004002U: return original_data::str_005E2A28;
    case 0x80004005U: return original_data::str_005E2A74;
    case 0x80040110U: return original_data::str_005E2BF8;
    case 0x80040154U: return original_data::str_005E28F8;
    case 0x80070002U: return original_data::str_005E2950;
    case 0x80070005U: return original_data::str_005E2D3C;
    case 0x8007000CU: return original_data::str_005E2CE4;
    case 0x8007000EU: return original_data::str_005E2AC4;
    case 0x80070015U: return original_data::str_005E2B7C;
    case 0x8007001EU: return original_data::str_005E2C38;
    case 0x80070057U: return original_data::str_005E298C;
    case 0x80070077U: return original_data::str_005E286C;
    case 0x800700AAU: return original_data::str_005E2C90;
    case 0x8007047EU: return original_data::str_005E27A0;
    case 0x80070481U: return original_data::str_005E27F8;
    case 0x800704DFU: return original_data::str_005E2BB8;
    default: return original_data::str_005E2E60;
    }
}

} // namespace dk
