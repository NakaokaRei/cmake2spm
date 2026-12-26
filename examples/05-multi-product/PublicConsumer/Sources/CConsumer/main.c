#include <roota/RootA.h>
#include <rootb/RootB.h>
#include <shared/Input.h>
#if __has_include(<hidden/Hidden.h>)
#error PRIVATE header escaped
#endif

int main(void) {
    SharedInput input = {40};
    return a_value(input) != 42 || b_value(input) != 43 || shared_value(input) != 42;
}
