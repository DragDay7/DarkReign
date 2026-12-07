#include <inttypes.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <smacker.h>

enum { track_count = 7, palette_bytes = 256 * 3 };
static const uint64_t fnv_offset = UINT64_C(14695981039346656037);

struct header {
    unsigned long width, height, frames;
    double frame_us;
    unsigned char scale, mask;
    unsigned long max_audio[track_count];
    uint32_t format[track_count];
    int ring;
};

static uint32_t le32(const unsigned char *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

/* Bound upfront sizes before the decoder allocates. This probe is for the owned
 * game inputs, not a hardened parser for arbitrary files. */
static int read_header(FILE *file, struct header *header)
{
    unsigned char bytes[104];
    if (fread(bytes, 1, sizeof bytes, file) != sizeof bytes ||
        (memcmp(bytes, "SMK2", 4) != 0 && memcmp(bytes, "SMK4", 4) != 0)) {
        fputs("missing SMK2/SMK4 header\n", stderr);
        return 0;
    }
    header->width = le32(bytes + 4);
    header->height = le32(bytes + 8);
    header->frames = le32(bytes + 12);
    const uint32_t timing = le32(bytes + 16);
    const uint32_t flags = le32(bytes + 20);
    if (!header->width || header->width > 2048 || header->width % 4 ||
        !header->height || header->height > 2048 || header->height % 4 ||
        !header->frames || header->frames > 20000 ||
        (timing > 1000 && timing < UINT32_MAX - 100000 + 1) ||
        flags > 7 || (flags & 6) == 6) {
        fputs("header video dimensions, frame count, timing or flags out of probe bounds\n", stderr);
        return 0;
    }
    header->frame_us = timing == 0 ? 100000.0 :
        timing <= 1000 ? 1000.0 * timing : 10.0 * (UINT32_MAX - timing + 1);
    header->ring = (flags & 1) != 0;
    header->scale = flags & 2 ? SMK_FLAG_Y_DOUBLE :
                    flags & 4 ? SMK_FLAG_Y_INTERLACE : SMK_FLAG_Y_NONE;

    for (unsigned track = 0; track < track_count; ++track) {
        header->max_audio[track] = le32(bytes + 24 + 4 * track);
        const uint32_t format = le32(bytes + 72 + 4 * track);
        header->format[track] = format;
        if (!(format & 0x40000000)) {
            continue;
        }
        header->mask |= (unsigned char)(1u << track);
        if (format & 0x0c000000) {
            fprintf(stderr, "track %u: Bink audio is not supported by libsmacker\n", track);
            return 0;
        }
        const uint32_t rate = format & 0x00ffffff;
        if (!header->max_audio[track] || header->max_audio[track] > 8 * 1024 * 1024 ||
            rate < 1000 || rate > 192000) {
            fprintf(stderr, "track %u: audio buffer or sample rate out of probe bounds\n", track);
            return 0;
        }
    }

    for (unsigned offset = 52; offset <= 68; offset += 4) {
        if (le32(bytes + offset) > 4 * 1024 * 1024) {
            fputs("Huffman data size out of probe bounds\n", stderr);
            return 0;
        }
    }
    return fseek(file, 0, SEEK_SET) == 0;
}

static uint64_t fingerprint(uint64_t hash, const unsigned char *bytes, size_t size)
{
    for (size_t i = 0; i < size; ++i) {
        hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    }
    return hash;
}

static int decode(smk movie, const struct header *header)
{
    unsigned long width, height, frames, rate[track_count];
    unsigned char scale, mask, channels[track_count], bits[track_count];
    double frame_us;
    if (smk_info_all(movie, NULL, &frames, &frame_us) != 0 ||
        smk_info_video(movie, &width, &height, &scale) != 0 ||
        smk_info_audio(movie, &mask, channels, bits, rate) != 0 ||
        width != header->width || height != header->height ||
        frames != header->frames || frame_us != header->frame_us ||
        scale != header->scale || mask != header->mask ||
        smk_enable_all(movie, (unsigned char)(SMK_VIDEO_TRACK | mask)) != 0) {
        fputs("libsmacker metadata or track enable mismatch\n", stderr);
        return 0;
    }
    for (unsigned track = 0; track < track_count; ++track) {
        if (!(mask & (1u << track))) {
            continue;
        }
        const uint32_t format = header->format[track];
        if (channels[track] != (format & 0x10000000 ? 2 : 1) ||
            bits[track] != (format & 0x20000000 ? 16 : 8) ||
            rate[track] != (format & 0x00ffffff)) {
            fprintf(stderr, "track %u: libsmacker PCM format mismatch\n", track);
            return 0;
        }
    }

    const size_t pixels = (size_t)width * height;
    uint64_t palette_hash = fnv_offset, video_hash = fnv_offset;
    uint64_t last_palette = 0, last_video = 0;
    unsigned palette_changes = 0, video_changes = 0;
    unsigned char rgb_values[256] = {0}, index_used[256] = {0};
    unsigned index_count = 0;
    int colored_palette = 0;
    uint64_t audio_hash[track_count], audio_bytes[track_count] = {0};
    unsigned chunks[track_count] = {0};
    int non_silent[track_count] = {0};
    for (unsigned track = 0; track < track_count; ++track) {
        audio_hash[track] = fnv_offset;
    }
    for (unsigned shade = 0; shade < 64; ++shade) {
        rgb_values[(shade << 2) | (shade >> 4)] = 1;
    }

    /* Ring frames are extra to the declared logical frame count. Don't loop
     * until SMK_LAST/SMK_DONE: a ring would allow a wrap. */
    for (unsigned long frame = 0; frame < frames; ++frame) {
        const int status = frame == 0 ? smk_first(movie) : smk_next(movie);
        const int expected = frame + 1 == frames && (!header->ring || frame == 0)
            ? SMK_LAST : SMK_MORE;
        unsigned long current;
        if (status != expected ||
            smk_info_all(movie, &current, NULL, NULL) != 0 || current != frame) {
            fprintf(stderr, "frame %lu: unexpected status/index (status %d, expected %d)\n",
                    frame, status, expected);
            return 0;
        }
        const unsigned char *palette = smk_get_palette(movie);
        const unsigned char *video = smk_get_video(movie);
        if (!palette || !video) {
            fprintf(stderr, "frame %lu: missing palette or indexed image\n", frame);
            return 0;
        }
        for (size_t i = 0; i < palette_bytes; ++i) {
            if (!rgb_values[palette[i]]) {
                fprintf(stderr, "frame %lu: invalid expanded palette component %zu\n", frame, i);
                return 0;
            }
            colored_palette |= palette[i] != 0;
        }
        for (size_t i = 0; i < pixels; ++i) {
            index_used[video[i]] = 1;
        }
        const uint64_t p = fingerprint(fnv_offset, palette, palette_bytes);
        const uint64_t v = fingerprint(fnv_offset, video, pixels);
        palette_changes += frame != 0 && p != last_palette;
        video_changes += frame != 0 && v != last_video;
        last_palette = p;
        last_video = v;
        palette_hash = fingerprint(palette_hash, palette, palette_bytes);
        video_hash = fingerprint(video_hash, video, pixels);

        for (unsigned char track = 0; track < track_count; ++track) {
            const unsigned long size = smk_get_audio_size(movie, track);
            if (!size) {
                continue;
            }
            const unsigned char *pcm = smk_get_audio(movie, track);
            if (!(mask & (1u << track)) || !pcm || size > header->max_audio[track] ||
                size % (channels[track] * (bits[track] / 8))) {
                fprintf(stderr, "frame %lu track %u: invalid PCM chunk (%lu bytes)\n",
                        frame, track, size);
                return 0;
            }
            const unsigned char silence = bits[track] == 8 ? 128 : 0;
            for (unsigned long i = 0; !non_silent[track] && i < size; ++i) {
                non_silent[track] = pcm[i] != silence;
            }
            ++chunks[track];
            audio_bytes[track] += size;
            audio_hash[track] = fingerprint(audio_hash[track], pcm, size);
        }
    }
    if (!header->ring && smk_next(movie) != SMK_DONE) {
        fputs("decoder did not finish after the declared frame count\n", stderr);
        return 0;
    }
    for (unsigned i = 0; i < 256; ++i) {
        index_count += index_used[i];
    }
    if (!colored_palette || index_count < 2 ||
        (frames > 1 && !palette_changes && !video_changes)) {
        fputs("no usable palette, indexed image diversity or frame progression\n", stderr);
        return 0;
    }
    printf("video %lux%lu frames=%lu frame_us=%.0f scale=%u ring=%d indices=%u "
           "palette_changes=%u video_changes=%u palette=%016" PRIx64 " indexed=%016" PRIx64 "\n",
           width, height, frames, frame_us, scale, header->ring, index_count, palette_changes,
           video_changes, palette_hash, video_hash);
    for (unsigned track = 0; track < track_count; ++track) {
        if (!(mask & (1u << track))) {
            continue;
        }
        if (!chunks[track]) {
            fprintf(stderr, "track %u: declared audio did not decode any PCM\n", track);
            return 0;
        }
        printf("track %u: %lu Hz %u-bit %u channel(s) chunks=%u bytes=%" PRIu64
               " non_silent=%d pcm=%016" PRIx64 "\n",
               track, rate[track], bits[track], channels[track], chunks[track], audio_bytes[track],
               non_silent[track], audio_hash[track]);
    }
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s FILE.smk\n", argv[0]);
        return EXIT_FAILURE;
    }
    FILE *file = fopen(argv[1], "rb");
    if (!file) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }
    struct header header = {0};
    if (!read_header(file, &header)) {
        fprintf(stderr, "%s: rejected SMK header\n", argv[1]);
        fclose(file);
        return EXIT_FAILURE;
    }
    /* libsmacker takes ownership of FILE, including on open failure. */
    smk movie = smk_open_filepointer(file, SMK_MODE_DISK);
    if (!movie) {
        fprintf(stderr, "%s: libsmacker could not open file\n", argv[1]);
        return EXIT_FAILURE;
    }
    const int passed = decode(movie, &header);
    smk_close(movie);
    if (!passed) {
        fprintf(stderr, "%s: decode validation failed\n", argv[1]);
    }
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
