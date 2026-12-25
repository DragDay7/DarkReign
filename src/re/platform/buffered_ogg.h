#pragma once

#include <SDL.h>

#include <cstdint>
#include <memory>
#include <new>
#include <vector>

namespace dk::audio_detail {

// Takes ownership of the file stream. The decoder only receives the resulting
// memory stream, so it never performs filesystem I/O under the mixer lock.
inline bool read_ogg(SDL_RWops* input, std::vector<std::uint8_t>& bytes) {
    const std::unique_ptr<SDL_RWops, decltype(&SDL_RWclose)> file(input, SDL_RWclose);
    constexpr Sint64 max_ogg_bytes = 64 * 1024 * 1024;
    const auto length = SDL_RWsize(file.get());
    if (length <= 0 || length > max_ogg_bytes) {
        SDL_SetError("Ogg track must be nonempty and at most 64 MiB");
        return false;
    }
    try {
        bytes.resize(static_cast<std::size_t>(length));
    } catch (const std::bad_alloc&) {
        SDL_OutOfMemory();
        return false;
    }
    if (SDL_RWread(file.get(), bytes.data(), 1, bytes.size()) != bytes.size()) {
        SDL_SetError("Could not read the entire Ogg track");
        return false;
    }
    return true;
}

} // namespace dk::audio_detail
