#include <HashSDK.h>
#if __has_include(<xxhash.h>)
#error PRIVATE xxHash header escaped
#endif
int main(void) { return hash_matches() ? 0 : 1; }
