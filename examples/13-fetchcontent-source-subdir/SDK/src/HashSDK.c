#include "HashSDK.h"
#include "xxhash.h"
int hash_matches(void) { return XXH32("",0,0) == 0x02cc5d05U; }
