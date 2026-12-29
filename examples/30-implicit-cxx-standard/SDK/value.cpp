#include "ImplicitCxx.h"
#include <numeric>
#include <vector>
int cpp_value(void) {
    const std::vector<int> values{13, 14, 15};
    return std::accumulate(values.begin(), values.end(), 0);
}
