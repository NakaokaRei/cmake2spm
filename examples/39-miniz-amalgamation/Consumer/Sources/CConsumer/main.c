#include <miniz.h>
#include <string.h>
int main(void) {
    const unsigned char input[] = "SwiftPM miniz";
    unsigned char compressed[128], output[sizeof(input)];
    mz_ulong compressed_size = sizeof(compressed), output_size = sizeof(output);
    if (mz_compress(compressed, &compressed_size, input, sizeof(input)) != MZ_OK) return 1;
    if (mz_uncompress(output, &output_size, compressed, compressed_size) != MZ_OK) return 1;
    return output_size != sizeof(input) || memcmp(input, output, sizeof(input)) != 0;
}
