#include <Offset.hpp>
#ifdef SAMPLE_FORWARDED_CONFIGURED_HEADER
#include <offset_config.h>
#endif
int offset_value() {
#ifdef SAMPLE_FORWARDED_CONFIGURED_HEADER
    return OFFSET_VALUE;
#else
    return 2;
#endif
}
