#include <sdk/SDK.h>
#if __has_include(<transform/Transform.h>) || __has_include(<detail/Detail.h>)
#error PRIVATE header leaked
#endif
int main(void) { return sdk_answer(41) == 42 ? 0 : 1; }
