#include <omega/Omega.h>
AlphaValue omega_value(void) {
    return (AlphaValue){gamma_answer() + delta_answer()};
}
