#include <roota/RootA.h>
#if __has_include(<hidden/Hidden.h>)
#error PRIVATE header escaped
#endif
int a_value(SharedInput input) { return shared_value(input); }
