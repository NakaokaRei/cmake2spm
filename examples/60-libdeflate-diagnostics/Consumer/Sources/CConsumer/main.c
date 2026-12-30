#include <libdeflate.h>
#include <string.h>

int main(void) {
    const char input[] = "libdeflate round trip: abc abc abc abc abc";
    unsigned char compressed[256], decoded[sizeof(input)];
    struct libdeflate_compressor *compressor = libdeflate_alloc_compressor(6);
    struct libdeflate_decompressor *decompressor = libdeflate_alloc_decompressor();
    if (!compressor || !decompressor) return 1;
    size_t size = libdeflate_deflate_compress(compressor, input, sizeof(input),
                                              compressed, sizeof(compressed));
    size_t actual = 0;
    enum libdeflate_result result = size ? libdeflate_deflate_decompress(
        decompressor, compressed, size, decoded, sizeof(decoded), &actual) : LIBDEFLATE_BAD_DATA;
    libdeflate_free_compressor(compressor);
    libdeflate_free_decompressor(decompressor);
    return result != LIBDEFLATE_SUCCESS || actual != sizeof(input) ||
           memcmp(decoded, input, sizeof(input)) != 0;
}
