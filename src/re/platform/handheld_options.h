#pragma once

namespace dk {

enum class HandheldOption { swap_shoulders, swap_face_buttons, fixed_resolution };

bool HandheldOptionEnabled(HandheldOption option) noexcept;
bool SetHandheldOption(HandheldOption option, bool enabled);

} // namespace dk
