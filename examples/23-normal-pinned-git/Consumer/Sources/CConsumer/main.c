#include <alpha/Alpha.h>
#include <beta/Beta.h>
#if __has_include(<cJSON.h>)
#error PRIVATE fetched header leaked
#endif
int main(void) { return alpha_answer() == 42 && beta_answer() == 43 ? 0 : 1; }
