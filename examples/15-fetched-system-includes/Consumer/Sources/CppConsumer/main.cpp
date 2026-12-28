#include "TestSDK.hpp"
#if __has_include(<gtest/gtest.h>)
#error PRIVATE gtest header exposed
#endif
int main(){ return test_answer()==42 ? 0 : 1; }
