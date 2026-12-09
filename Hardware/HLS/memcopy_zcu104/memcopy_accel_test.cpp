#include <stdio.h>
#include "memcopy_accel_tb_data.h"

void memcopy_accel(uint32_t* src, uint32_t* dst, uint32_t len);

int main() {
    const unsigned SIZE = 1024;  // Matches m_axi co-simulation depth
    uint32_t src[SIZE], dst[SIZE];
    const unsigned lengths[] = {0, 1, 31, 32, 33, 64, 1023, 1024};
    for (unsigned k = 0; k < sizeof(lengths) / sizeof(lengths[0]); ++k) {
        const unsigned words = lengths[k];
        for (unsigned i = 0; i < SIZE; ++i) {
            src[i] = i + 1;
            dst[i] = 0xdeadbeefU;
        }
        memcopy_accel(src, dst, words * sizeof(src[0]));
        for (unsigned i = 0; i < SIZE; ++i) {
            if (dst[i] != (i < words ? src[i] : 0xdeadbeefU)) {
                fprintf(stderr, "Mismatch: words=%u index=%u\n", words, i);
                return 1;
            }
        }
    }
    puts("Test passed!");
    return 0;
}
