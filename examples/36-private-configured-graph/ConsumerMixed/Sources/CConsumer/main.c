#include <root_api.h>
#include <middle_api.h>
#if __has_include(<leaf_api.h>) || __has_include(<config.h>)
#error PRIVATE implementation headers escaped
#endif
int main(void) { return root_value() != 42 || middle_value() != 41; }
