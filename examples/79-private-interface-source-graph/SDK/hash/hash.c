#include <Hash.h>
#include <xxhash.h>
int hash_valid(void) { return XXH32("abc", 3, 0) == 0x32d153ffU; }
