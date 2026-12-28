#include <spng.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    const unsigned char pixel[4] = {18, 52, 86, 255};
    unsigned char restored[4] = {0};
    struct spng_ihdr header = {0};
    header.width = 1;
    header.height = 1;
    header.bit_depth = 8;
    header.color_type = SPNG_COLOR_TYPE_TRUECOLOR_ALPHA;
    int result = 1;
    int error = 0;
    size_t png_size = 0, output_size = 0;
    void *png = NULL;
    spng_ctx *encoder = spng_ctx_new(SPNG_CTX_ENCODER);
    spng_ctx *decoder = spng_ctx_new(0);
    if (!encoder || !decoder) goto done;
    if (spng_set_option(encoder, SPNG_ENCODE_TO_BUFFER, 1) ||
        spng_set_ihdr(encoder, &header) ||
        spng_encode_image(encoder, pixel, sizeof(pixel), SPNG_FMT_PNG, SPNG_ENCODE_FINALIZE))
        goto done;
    png = spng_get_png_buffer(encoder, &png_size, &error);
    if (!png || error || !png_size || spng_set_png_buffer(decoder, png, png_size) ||
        spng_decoded_image_size(decoder, SPNG_FMT_RGBA8, &output_size) ||
        output_size != sizeof(restored) ||
        spng_decode_image(decoder, restored, sizeof(restored), SPNG_FMT_RGBA8, 0))
        goto done;
    result = memcmp(pixel, restored, sizeof(pixel)) != 0;
done:
    spng_ctx_free(decoder);
    spng_ctx_free(encoder);
    free(png);
    return result;
}
