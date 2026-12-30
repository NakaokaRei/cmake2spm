#include <lz4.h>
#include <lz4file.h>
#include <string.h>

int main(void) {
    const char input[] = "LZ4 compression";
    char compressed[128], output[sizeof input];
    int count = LZ4_compress_default(input, compressed, sizeof input, sizeof compressed);
    if (count <= 0) return 1;
    if (LZ4_decompress_safe(compressed, output, count, sizeof output) != sizeof input) return 2;
    if (memcmp(input, output, sizeof input) != 0) return 3;

    // The installed lz4file.h includes the compatibility header missing
    // from upstream's install list. Exercise this API as a separate consumer.
    FILE *file = tmpfile();
    if (!file) return 4;
    LZ4_writeFile_t *writer = NULL;
    if (LZ4F_isError(LZ4F_writeOpen(&writer, file, NULL))) return 5;
    if (LZ4F_write(writer, input, sizeof input) != sizeof input) return 6;
    if (LZ4F_isError(LZ4F_writeClose(writer))) return 7;
    rewind(file);
    LZ4_readFile_t *reader = NULL;
    if (LZ4F_isError(LZ4F_readOpen(&reader, file))) return 8;
    if (LZ4F_read(reader, output, sizeof output) != sizeof output) return 9;
    if (LZ4F_isError(LZ4F_readClose(reader))) return 10;
    if (fclose(file) != 0) return 11;
    return memcmp(input, output, sizeof input) != 0;
}
