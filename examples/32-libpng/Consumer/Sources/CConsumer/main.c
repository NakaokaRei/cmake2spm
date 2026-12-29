#include <png.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    png_image image = {0};
    image.version = PNG_IMAGE_VERSION;
    image.width = 1; image.height = 1; image.format = PNG_FORMAT_RGBA;
    const unsigned char pixel[4] = {42, 17, 99, 255};
    png_alloc_size_t size = 0;
    if (!png_image_write_to_memory(&image, NULL, &size, 0, pixel, 0, NULL)) return 1;
    unsigned char *encoded = malloc(size);
    if (!encoded || !png_image_write_to_memory(&image, encoded, &size, 0, pixel, 0, NULL)) return 2;
    png_image_free(&image);
    memset(&image, 0, sizeof(image)); image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, encoded, size)) return 3;
    if (image.width != 1 || image.height != 1) return 4;
    image.format = PNG_FORMAT_RGBA;
    unsigned char decoded[4] = {0};
    if (!png_image_finish_read(&image, NULL, decoded, 0, NULL)) return 5;
    png_image_free(&image); free(encoded);
    return memcmp(pixel, decoded, 4) != 0;
}
