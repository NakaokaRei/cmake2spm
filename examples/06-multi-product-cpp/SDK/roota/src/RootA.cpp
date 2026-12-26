#include <roota/RootA.hpp>
#if __has_include(<hidden/Hidden.hpp>)
#error PRIVATE header escaped
#endif
SharedInput make_input() { return {40}; }
int a_value(SharedInput input) { return shared_value(input); }
