#include <cbor.h>

int main(void) {
    const unsigned char input[] = {0x18, 42};
    struct cbor_load_result result;
    cbor_item_t *item = cbor_load(input, sizeof input, &result);
    if (!item) return 1;
    int status = result.read != sizeof input || cbor_get_int(item) != 42;
    cbor_decref(&item);
    return status;
}
