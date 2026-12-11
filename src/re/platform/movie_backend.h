#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

struct smk_t;

namespace dk::movie {

struct Frame {
    const std::uint8_t* indices{};
    const std::uint8_t* palette{}; // 256 RGB entries
    int width{}, height{};
    const void* pcm{};
    std::size_t pcm_bytes{};
};

// Clip against the destination, preserving its row padding. Scaling is 1x or
// 2x on each axis; the caller owns pitch * height writable bytes.
bool blit(Frame, void* destination, int width, int height, int pitch,
          int x, int y, int scale = 1, int y_scale = 1) noexcept;

class Movie {
public:
    enum class Step { frame, end, error };
    Movie() = default;
    ~Movie();
    Movie(const Movie&) = delete;
    Movie& operator=(const Movie&) = delete;

    // Takes ownership even when opening fails. The first frame is decoded
    // only after the bounded stream header/table/record checks pass.
    bool open(std::FILE* owned, bool audio);
    bool rewind();
    Step advance();
    Frame frame() const noexcept;
    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    int y_scale() const noexcept { return y_scale_; }
    std::int64_t frame_us() const noexcept { return frame_us_; }
    bool frame_elapsed() const noexcept;
    unsigned frames() const noexcept { return frames_; }
    unsigned index() const noexcept { return index_; }
    int rate() const noexcept { return rate_; }
    int channels() const noexcept { return channels_; }
    int bits() const noexcept { return bits_; }
    const std::string& error() const noexcept { return error_; }

private:
    bool open_decoder();
    bool step(bool first);
    std::FILE* source_{};
    smk_t* decoder_{};
    int width_{}, height_{}, y_scale_{1}, track_{-1}, rate_{}, channels_{}, bits_{};
    std::int64_t frame_us_{};
    std::uint64_t started_ms_{};
    unsigned frames_{}, index_{};
    unsigned char enabled_{};
    bool ring_{}, valid_{};
    std::string error_;
};

} // namespace dk::movie
