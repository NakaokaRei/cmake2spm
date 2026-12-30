#include <utf8proc.h>
#include <string.h>
int main(void) {
  const utf8proc_uint8_t input[] = {0x65,0xcc,0x81,0};
  utf8proc_uint8_t *out=utf8proc_NFC(input);
  int result = !out || strcmp((const char *)out,"\xc3\xa9") != 0;
  utf8proc_free(out); return result;
}
