#include <SDK.h>
#include <cstdio>
#if __has_include(<First.hpp>) || __has_include(<Second.hpp>) || __has_include(<Third.hpp>)
#error Private source header leaked
#endif
int main() { std::printf("%d\n", sdk_answer()); return sdk_answer() != 42; }
