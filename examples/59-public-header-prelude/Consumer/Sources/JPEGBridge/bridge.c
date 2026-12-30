#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <jpeglib.h>
#include "bridge.h"

int jpeg_roundtrip(void) {
    struct jpeg_compress_struct encoder;
    struct jpeg_decompress_struct decoder;
    struct jpeg_error_mgr enc_error, dec_error;
    unsigned char pixel[6] = {42, 42, 42, 42, 42, 42};
    unsigned char result[6] = {0};
    unsigned char *encoded = NULL;
    unsigned long encoded_size = 0;
    encoder.err = jpeg_std_error(&enc_error);
    jpeg_create_compress(&encoder);
    jpeg_mem_dest(&encoder, &encoded, &encoded_size);
    encoder.image_width = 2;
    encoder.image_height = 1;
    encoder.input_components = 3;
    encoder.in_color_space = JCS_RGB;
    jpeg_set_defaults(&encoder);
    jpeg_set_quality(&encoder, 100, TRUE);
    jpeg_start_compress(&encoder, TRUE);
    JSAMPROW row = pixel;
    jpeg_write_scanlines(&encoder, &row, 1);
    jpeg_finish_compress(&encoder);
    jpeg_destroy_compress(&encoder);

    decoder.err = jpeg_std_error(&dec_error);
    jpeg_create_decompress(&decoder);
    jpeg_mem_src(&decoder, encoded, encoded_size);
    if (jpeg_read_header(&decoder, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&decoder);
        free(encoded);
        return 0;
    }
    decoder.out_color_space = JCS_RGB;
    jpeg_start_decompress(&decoder);
    int ok = decoder.output_width == 2 && decoder.output_height == 1 &&
             decoder.output_components == 3;
    if (ok) {
        row = result;
        ok = jpeg_read_scanlines(&decoder, &row, 1) == 1;
        if (ok) jpeg_finish_decompress(&decoder);
    }
    jpeg_destroy_decompress(&decoder);
    free(encoded);
    for (int i = 0; i < 6; ++i)
        if (result[i] < 40 || result[i] > 44) ok = 0;
    return ok;
}
