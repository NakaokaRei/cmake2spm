extern "C" {
#include <RemoteNumber.h>
int sdk_json(void);
}
#include "version.h"
#include "sdk_offset.hpp"
extern "C" int sdk_core(void) {
    return remotenumber_value() + sdk_json() + SDK_VERSION + sdk_offset();
}
