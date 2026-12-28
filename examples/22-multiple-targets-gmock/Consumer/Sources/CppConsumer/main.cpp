#include <TestSDK.hpp>
#if __has_include(<gtest/gtest.h>) || __has_include(<gmock/gmock.h>)
#error PRIVATE GoogleTest or GoogleMock header exposed
#endif
int main() { return test_answer() == 42 ? 0 : 1; }
