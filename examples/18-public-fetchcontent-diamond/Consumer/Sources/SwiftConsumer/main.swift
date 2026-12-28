import Omega
precondition(omega_value().value == 85)
#if CHECK_PRIVATE_API
#if canImport(cjson)
import cjson
#endif
_ = cJSON_Version()
#endif
