#if __has_include(<detail/Detail.hpp>)
#error Detail must stay private unless selected
#endif
#include <roota/RootA.hpp>
#include <rootb/RootB.hpp>
#include <shared/Input.hpp>
#if __has_include(<hidden/Hidden.hpp>)
#error PRIVATE header escaped
#endif
int main() {
    auto input = make_input();
    return a_value(input) != 42 || b_value(input) != 43 || shared_value(input) != 42;
}
