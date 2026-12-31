#include <iostream>

int one();
int main() {
    std::cout << one() << '\n';
    return one() != 42;
}
