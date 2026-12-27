import HashSDK
precondition(hash_matches() == 1)

#if CHECK_PRIVATE_API
_ = XXH32(nil, 0, 0)
#endif
