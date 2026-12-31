#include <array>
#include <numeric>

int four() {
    constexpr std::array<int, 3> values{10, 12, 17};
    return std::accumulate(values.begin(), values.end(), 0);
}
