#include <core/Value.hpp>
#ifdef SAMPLE_PREBUILT_HEADER
#include <version.h>
#endif
NumberValue core_value() {
#ifdef SAMPLE_PREBUILT_HEADER
    return number_value() + CORE_VERSION;
#else
    return number_value();
#endif
}
