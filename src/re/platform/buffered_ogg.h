#pragma once

#include <SDL.h>

#include <cstdint>
#include <memory>
#include <new>
#include <system_error>
#include <thread>
#include <utility>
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

// Single-slot background prefetcher for the upcoming Ogg music track so track
// transitions do not block the game thread on filesystem I/O.
class OggPrefetcher {
public:
    ~OggPrefetcher() { clear(); }

    template<class OpenStream>
    void start(unsigned track, OpenStream open_stream) noexcept {
        join();
        if (!track || (track_ == track && !bytes_.empty())) return;
        track_ = 0;
        std::vector<std::uint8_t>{}.swap(bytes_);
        try {
            worker_ = std::thread([this, track, open = std::move(open_stream)]() mutable {
                try {
                    auto* stream = open();
                    if (!stream) return;
                    std::vector<std::uint8_t> loaded;
                    if (!read_ogg(stream, loaded)) return;
                    bytes_.swap(loaded);
                    track_ = track;
                } catch (...) {
                    // Best-effort prefetch; start_music() falls back to synchronous read.
                }
            });
        } catch (const std::system_error&) {
            // Fall back to synchronous read in start_music().
        }
    }

    bool take(unsigned track, std::vector<std::uint8_t>& out) noexcept {
        join();
        if (!track || track_ != track || bytes_.empty()) return false;
        out.swap(bytes_);
        std::vector<std::uint8_t>{}.swap(bytes_);
        track_ = 0;
        return true;
    }

    void clear() noexcept {
        join();
        track_ = 0;
        std::vector<std::uint8_t>{}.swap(bytes_);
    }

private:
    void join() noexcept {
        if (worker_.joinable()) worker_.join();
    }

    std::thread worker_;
    unsigned track_{};
    std::vector<std::uint8_t> bytes_;
};

} // namespace dk::audio_detail
