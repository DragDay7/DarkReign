#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <smacker.h>

enum { header_size = 104, chunk_size = 12, track_flag = 2 };

static void put_le32(unsigned char *out, unsigned value)
{
    for (unsigned i = 0; i < 4; ++i) {
        out[i] = (unsigned char)(value >> (8 * i));
    }
}

/* Build a two-frame SMK with no video trees, synthetic mono DPCM track 0,
 * and a valid one-sample first frame. Change only the second audio record. */
static int exercise(const char *label, unsigned length, unsigned decoded_size,
                    unsigned payload, unsigned frame_flags, int disable,
                    int expected_status)
{
    unsigned char file[header_size + 8 + 2 + 1 + 2 * chunk_size] = {0};
    memcpy(file, "SMK2", 4);
    put_le32(file + 4, 4);
    put_le32(file + 8, 4);
    put_le32(file + 12, 2);
    put_le32(file + 24, 8);
    put_le32(file + 52, 1);
    put_le32(file + 72, 0xc0002b11u);
    put_le32(file + header_size, chunk_size);
    put_le32(file + header_size + 4, chunk_size);
    file[header_size + 8] = track_flag;
    file[header_size + 9] = (unsigned char)frame_flags;

    unsigned char *first = file + header_size + 11;
    put_le32(first, 10);
    put_le32(first + 4, 1);
    first[8] = 0x21;
    first[9] = 0x09;

    unsigned char *second = first + chunk_size;
    put_le32(second, length);
    put_le32(second + 4, decoded_size);
    second[8] = (unsigned char)payload;

    smk movie = smk_open_memory(file, sizeof file);
    if (!movie) {
        fprintf(stderr, "%s: fixture open failed\n", label);
        return 0;
    }
    const unsigned char *pcm = smk_get_audio(movie, 0);
    if (!pcm || smk_enable_all(movie, SMK_AUDIO_TRACK_0) != 0 ||
        smk_first(movie) != SMK_MORE || smk_get_audio_size(movie, 0) != 1 ||
        pcm[0] != 0x49 || (disable && smk_enable_all(movie, 0) != 0)) {
        fprintf(stderr, "%s: first-frame setup did not decode expected PCM\n", label);
        smk_close(movie);
        return 0;
    }
    const int status = smk_next(movie);
    const unsigned long size = smk_get_audio_size(movie, 0);
    smk_close(movie);
    if (status != expected_status || size != 0) {
        fprintf(stderr, "%s: status=%d (expected=%d), PCM bytes=%lu (expected=0)\n",
                label, status, expected_status, size);
        return 0;
    }
    printf("PASS %s\n", label);
    return 1;
}

int main(void)
{
    int passed = 1;
    passed &= exercise("zero outer length", 0, 1, 0, track_flag, 0, SMK_ERROR);
    passed &= exercise("disabled track still bounds checked", 3, 1, 0, track_flag, 1, SMK_ERROR);
    passed &= exercise("outer length exceeds frame", 13, 1, 0, track_flag, 0, SMK_ERROR);
    passed &= exercise("missing DPCM DataPresent bit", 8, 1, 0, track_flag, 0, SMK_ERROR);
    passed &= exercise("invalid decoded size", 10, 9, 1, track_flag, 0, SMK_ERROR);
    passed &= exercise("truncated initial DPCM sample", 9, 1, 1, track_flag, 0, SMK_ERROR);
    passed &= exercise("DataPresent zero is empty PCM", 9, 1, 0, track_flag, 0, SMK_LAST);
    passed &= exercise("disabled track clears stale PCM", 9, 1, 0, track_flag, 1, SMK_LAST);
    passed &= exercise("omitted track clears stale PCM", 0, 1, 0, 0, 0, SMK_LAST);
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
