#if __has_include(<detail/Detail.hpp>)
#error Detail must stay private unless selected
#endif
#include <roota/RootA.hpp>
#include <rootb/RootB.hpp>
#include <hidden/Hidden.hpp>
int main() {
    auto input = make_input();
    return a_value(input) != 42 || b_value(input) != 43 || make_hidden_value().get() != 2;
}
