#include <sdk/SDK.h>
#include <transform/Transform.h>
#if __has_include(<detail/Detail.h>)
#error Nested PRIVATE header leaked
#endif
int sdk_answer(int input) { return transform_answer(input); }
