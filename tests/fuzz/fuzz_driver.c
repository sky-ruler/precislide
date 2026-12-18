#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static uint64_t xorshift64(uint64_t *state) {
    uint64_t x = *state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *state = x;
    return x;
}

static void run_file(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return;
    }
    long sz = ftell(fp);
    if (sz < 0 || sz > (1L << 20)) {
        fclose(fp);
        return;
    }
    rewind(fp);
    uint8_t *buf = malloc((size_t)(sz > 0 ? sz : 1));
    if (!buf) {
        fclose(fp);
        return;
    }
    size_t rd = sz > 0 ? fread(buf, 1, (size_t)sz, fp) : 0;
    fclose(fp);
    LLVMFuzzerTestOneInput(buf, rd);
    free(buf);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        run_file(argv[i]);
    }

    /* Deterministic empty + pseudo-random mutation sweep across all C11/POSIX targets */
    uint8_t empty[1] = {0};
    LLVMFuzzerTestOneInput(empty, 0);

    uint64_t rng = 0x9e3779b97f4a7c15ULL ^ (uint64_t)argc;
    uint8_t fuzz_buf[512];
    for (int iter = 0; iter < 2000; iter++) {
        size_t len = (size_t)(xorshift64(&rng) % sizeof(fuzz_buf));
        for (size_t i = 0; i < len; i += 8) {
            uint64_t v = xorshift64(&rng);
            for (size_t j = 0; j < 8 && i + j < len; j++) {
                fuzz_buf[i + j] = (uint8_t)((v >> (j * 8)) & 0xffu);
            }
        }
        LLVMFuzzerTestOneInput(fuzz_buf, len);
    }

    printf("fuzz_driver (%s): corpus(%d files) + 2000 mutations passed\n",
           argc > 0 ? argv[0] : "fuzz", argc > 1 ? argc - 1 : 0);
    return 0;
}
