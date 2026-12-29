#include "MathSDK.h"
#include <cmath>
double compute_remainder(double value, double divisor) {
    return std::fmod(value, divisor);
}
