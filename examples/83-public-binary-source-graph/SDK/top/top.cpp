#include <Top.hpp>
#ifdef SAMPLE_MIXED_PRIVATE
#include <Side.h>
#include <Offset.hpp>
#endif
NumberValue top_value() {
#ifdef SAMPLE_MIXED_PRIVATE
    return middle_value() + 1 + side_value() + offset_value();
#else
    return middle_value() + 1;
#endif
}
