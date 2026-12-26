#include <roota/RootA.hpp>
#include <rootb/RootB.hpp>
#include <hidden/Hidden.hpp>
#include <detail/Detail.hpp>
int main() { auto input = make_input(); return a_value(input) == 42 && b_value(input) == 43 && make_hidden_value().get() == 2 && detail_offset() == 2 ? 0 : 1; }
