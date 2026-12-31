#include <SDK.h>
#include <xxhash.h>
#include <Offset.h>
int sdk_answer(void) {
  return XXH32("abc", 3, 0) == 0x32d153ffU ? offset() : 0;
}
