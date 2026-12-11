#include "editor/me_main.h"
#include "editor/me.h"

#include "core/dk_globals.h"
#include "core/tlog.h"

namespace dk {
namespace {

using DesktopMethod = void (*)(void*, void*);
using DesktopRun = int (*)(void*, void*);

template<class Method>
Method desktop_method(void* desktop, std::size_t offset) {
    const auto* table = *static_cast<const std::uintptr_t**>(desktop);
    return reinterpret_cast<Method>(table[offset / 4]);
}


} // namespace

void Me_Main() {
    if (me_mono_active()) {
        // 004D6B14/004D6B22: preserve the logical cursor writes. Protected-mode
        // standalone does not have the pinned physical VGA buffer at 0xB0000.
        me_mono_reserved_bytes() = 0x1E0;
        me_mono_column_bytes() = me_mono_reserved_bytes() % 0xA0;
        me_mono_row() = me_mono_reserved_bytes() / 0xA0;
    }
    me_log_source() = original_data::str_005FD654;
    me_log_line() = 0x31F;
    tlog(0x80, original_data::str_005FD680);

    auto& editor = me_editor_prefix();
    editor.asset_root = ::dk::tactics_save_state.interface_directory;
    me_object_allocations() = 0;
    ::dk::me::InitializeSystem(&editor, nullptr);
    ::dk::me::ConstructDesktop(&editor, nullptr);
    desktop_method<DesktopMethod>(editor.desktop, 0x28)(editor.desktop, nullptr);
    desktop_method<DesktopRun>(editor.desktop, 0x38)(editor.desktop, nullptr);
    desktop_method<DesktopMethod>(editor.desktop, 0x2C)(editor.desktop, nullptr);
    desktop_method<DesktopMethod>(editor.desktop, 0x24)(editor.desktop, nullptr);
    ::dk::me::Shutdown(&editor, nullptr);

    me_log_source() = original_data::str_005FD698;
    me_log_line() = 0x323;
    tlog(0x80, original_data::str_005FD6C4, static_cast<int>(me_object_allocations()));
}

} // namespace dk
