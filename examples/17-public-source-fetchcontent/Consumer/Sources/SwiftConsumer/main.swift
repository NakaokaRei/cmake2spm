import Beta
precondition(beta_value().value == 43)
#if CHECK_PRIVATE_API
#if canImport(cjson)
import cjson
#endif
_ = cJSON_Version()
#endif
