#include <omega/Omega.hpp>
#if __has_include(<pugixml.hpp>)
#error PRIVATE fetched header leaked through the C++ diamond
#endif
int main() {
    AlphaValue result = omega_value();
    return result.value == 85 && beta_value().value == 43 &&
           alpha_answer() == 42 ? 0 : 1;
}
