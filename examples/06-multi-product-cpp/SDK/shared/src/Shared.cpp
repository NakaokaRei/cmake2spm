#if __has_include(<detail/Detail.hpp>)
#error Nested PRIVATE header must not leak through Hidden
#endif
#include <shared/Input.hpp>
#include <hidden/Hidden.hpp>
#if __cplusplus >= 202002L
#include <span>
#endif
int shared_value(SharedInput input) {
    int values[]{input.get()};
#if __cplusplus >= 202002L
    return std::span<const int>(values).front() + hidden_offset();
#else
    return values[0] + hidden_offset();
#endif
}
