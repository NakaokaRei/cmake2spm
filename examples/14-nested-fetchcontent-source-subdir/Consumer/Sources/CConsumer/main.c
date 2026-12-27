#include <NestedSDK.h>
#if __has_include(<TinyValue.h>)
#error PRIVATE dependency header escaped
#endif
int main(void) { return nested_answer() == 42 ? 0 : 1; }
