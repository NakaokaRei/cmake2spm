#include <SDK.h>
#include <stdio.h>
#if __has_include(<xxhash.h>) || __has_include(<cJSON.h>) || __has_include(<Hash.h>) || __has_include(<Json.h>) || __has_include(<Parser.h>)
#error Private source header leaked
#endif
int main(void) { printf("%d\n", sdk_answer()); return sdk_answer() != 42; }
