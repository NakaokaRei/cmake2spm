#include "Bridge.h"
#include <double-conversion/double-conversion.h>

double parse_example_number(void) {
    const double_conversion::StringToDoubleConverter converter(
        double_conversion::StringToDoubleConverter::NO_FLAGS, 0.0, -1.0, nullptr, nullptr);
    constexpr char input[] = "-42125e-3";
    int processed = 0;
    constexpr int length = sizeof(input) - 1;
    const double value = converter.StringToDouble(input, length, &processed);
    return processed == length ? value : 0.0;
}
