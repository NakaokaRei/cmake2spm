#include <RemoteNumber.h>
#include "version.h"
int sdk_json(void);
int sdk_core(void) { return remotenumber_value() + sdk_json() + SDK_VERSION; }
