import TestSDK
precondition(test_answer() == 42)
#if CHECK_PRIVATE_API
#if canImport(gmock)
import gmock
#endif
#if canImport(gtest)
import gtest
#endif
_ = testing.AssertionSuccess()
#endif
