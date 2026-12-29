#include <middle_api.h>
#include "config.h"
int middle_value(void) { return leaf_value() + MIDDLE_BONUS; }
int middle_tick(void) { return leaf_next(); }
