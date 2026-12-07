#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/utsname.h>

#ifndef __aarch64__
#error This probe must be compiled for aarch64.
#endif

_Static_assert(sizeof(void *) == 8, "Expected the LP64 address width");
_Static_assert(sizeof(uint32_t) == 4, "Expected four-byte legacy words");

int main(void) {
    struct utsname system;
    uint32_t word = UINT32_C(0x04030201);
    const unsigned char *bytes = (const unsigned char *)&word;
    if (uname(&system) != 0 || bytes[0] != 1 || bytes[3] != 4) {
        fputs("Expected a little-endian Linux system\n", stderr);
        return 1;
    }
    printf("machine=%s release=%s host_pointer=%zu legacy_word=%zu\n",
           system.machine, system.release, sizeof(void *), sizeof(word));
    return 0;
}
