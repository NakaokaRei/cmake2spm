#include <detail/Detail.hpp>
#if __has_include(<hidden/Hidden.hpp>)
#error Hidden must not be exposed by Detail
#endif
int main() { return detail_offset() == 2 ? 0 : 1; }
