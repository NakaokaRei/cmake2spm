#include <array>

int engine_answer() {
    constexpr std::array<int, 2> terms{19, 23};
    return terms[0] + terms[1];
}
