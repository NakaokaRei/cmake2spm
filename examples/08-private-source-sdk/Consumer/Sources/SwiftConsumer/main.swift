import SDK
precondition(sdk_answer(41) == 42)
#if CHECK_PRIVATE_API
_ = transform_answer(41)
#endif
