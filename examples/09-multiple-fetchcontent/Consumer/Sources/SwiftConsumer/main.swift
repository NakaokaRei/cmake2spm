import Alpha
import Beta
precondition(alpha_answer() == 42)
precondition(beta_answer() == 43)
#if CHECK_PRIVATE_API
#if canImport(cjson)
import cjson
#endif
_ = cJSON_Version()
#endif
