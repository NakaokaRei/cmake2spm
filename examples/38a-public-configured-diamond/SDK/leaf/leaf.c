#include <leaf_api.h>
#include "config.h"
int leaf_value(void) { return LEAF_VALUE; }
int leaf_next(void) { static int value = 0; return ++value; }
