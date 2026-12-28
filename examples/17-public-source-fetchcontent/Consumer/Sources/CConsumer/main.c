#include <beta/Beta.h>
#if __has_include(<cJSON.h>)
#error PRIVATE fetched header leaked into Beta consumer
#endif
int main(void) {
    AlphaValue value = beta_value();
    return value.value == 43 && alpha_answer() == 42 ? 0 : 1;
}
