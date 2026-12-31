#include <lib1.h>
#include <xxhash.h>
int lib1_value() { return XXH32("abc", 3, 0) == 0x32D153FFU ? 38 : -1; }
