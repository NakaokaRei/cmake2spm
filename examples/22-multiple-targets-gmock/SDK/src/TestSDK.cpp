#include <TestSDK.hpp>
#include <gmock/gmock.h>
int test_answer() { ::testing::Matcher<int> matcher = ::testing::Eq(42); return matcher.Matches(42) ? 42 : 0; }
