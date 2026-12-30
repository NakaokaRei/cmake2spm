#include <side_api.h>
#include "config.h"
int side_value(void) { return leaf_value() + SIDE_OFFSET; }
int side_tick(void) { return leaf_next(); }
