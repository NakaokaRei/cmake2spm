#include "RawZlibSDK.h"
#include <string.h>
#include <zlib.h>

int zlib_round_trip(void) {
    const unsigned char message[] = "A native zlib library";
    unsigned char compressed[128], restored[128];
    uLongf compressed_length = sizeof(compressed);
    uLongf restored_length = sizeof(restored);
    if (compress(compressed, &compressed_length, message, sizeof(message)) != Z_OK)
        return -1;
    if (uncompress(restored, &restored_length, compressed, compressed_length) != Z_OK)
        return -2;
    return restored_length == sizeof(message) && !memcmp(message, restored, sizeof(message)) ? 42 : -3;
}
