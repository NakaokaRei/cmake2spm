#include <omega/Omega.h>
#if __has_include(<cJSON.h>)
#error PRIVATE fetched header leaked through the diamond
#endif
int main(void) {
    AlphaValue result = omega_value();
    return result.value == 85 && beta_value().value == 43 &&
           alpha_answer() == 42 ? 0 : 1;
}
