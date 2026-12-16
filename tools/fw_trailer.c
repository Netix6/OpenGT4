/* Copies the raw firmware (objcopy) and appends 8 bytes: "OGT4", then the zip CRC-32 (low byte first) of
 * everything before. The plugin refuses a file without this trailer or with a wrong CRC, and strips it before
 * sending. Usage: fw_trailer <input.raw> <output.bin> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t crc32(const unsigned char *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    return ~c;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: fw_trailer <input.raw> <output.bin>\n");
        return 2;
    }
    FILE *in = fopen(argv[1], "rb");
    if (in == NULL) {
        perror(argv[1]);
        return 1;
    }
    static unsigned char buf[1u << 20];
    size_t n = fread(buf, 1, sizeof buf - 8u, in);
    int too_big = !feof(in);
    fclose(in);
    if (too_big || n == 0u) {
        fprintf(stderr, "%s: empty or over 1 MB\n", argv[1]);
        return 1;
    }
    uint32_t crc = crc32(buf, n);
    const unsigned char tail[8] = {'O', 'G', 'T', '4', (unsigned char)crc, (unsigned char)(crc >> 8),
                                   (unsigned char)(crc >> 16), (unsigned char)(crc >> 24)};
    FILE *out = fopen(argv[2], "wb");
    if (out == NULL || fwrite(buf, 1, n, out) != n || fwrite(tail, 1, 8, out) != 8u || fclose(out) != 0) {
        perror(argv[2]);
        return 1;
    }
    printf("%s: %zu bytes + OGT4 trailer, CRC-32 %08X\n", argv[2], n, (unsigned)crc);
    return 0;
}
