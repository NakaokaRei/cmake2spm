#include <hidden/Hidden.hpp>
#include <cmath>
int HiddenValue::get() const { return value; }
HiddenValue make_hidden_value() { return {2}; }
int hidden_offset() {
    volatile double angle = 0.0;
    return static_cast<int>(std::cos(angle)) + 1;
}
