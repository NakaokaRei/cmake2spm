#include <SDK.h>
#if __has_include(<outer/Outer.h>) || __has_include(<inner/Inner.h>)
#error PRIVATE fetched headers leaked
#endif
int main(void) { return sdk_value() == 42 ? 0 : 1; }
