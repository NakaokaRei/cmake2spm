#include <rootb/RootB.h>
#if __has_include(<hidden/Hidden.h>)
#error PRIVATE header escaped
#endif
int b_value(SharedInput input) { return shared_value(input) + 1; }
