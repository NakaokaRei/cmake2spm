#include <roota/RootA.h>
#include <rootb/RootB.h>
#include <hidden/Hidden.h>
int main(void) {
    SharedInput input = {40};
    return a_value(input) != 42 || b_value(input) != 43 || hidden_offset() != 2;
}
