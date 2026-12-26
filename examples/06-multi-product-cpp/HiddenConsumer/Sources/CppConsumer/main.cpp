#if __has_include(<detail/Detail.hpp>)
#error Detail must stay private unless selected
#endif
#include <hidden/Hidden.hpp>
int main() { return make_hidden_value().get() != 2; }
