import SDK
precondition(sdk_value() == 42)
#if CHECK_PRIVATE_API
#if canImport(Outer)
import Outer
#endif
_ = outer_value()
#endif
