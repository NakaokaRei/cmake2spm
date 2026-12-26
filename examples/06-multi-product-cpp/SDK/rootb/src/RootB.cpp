#include <rootb/RootB.hpp>
#if __has_include(<hidden/Hidden.hpp>)
#error PRIVATE header escaped
#endif
int b_value(SharedInput input) { return shared_value(input) + 1; }
