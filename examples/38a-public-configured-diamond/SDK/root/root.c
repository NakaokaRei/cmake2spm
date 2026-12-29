#include <root_api.h>
#include "config.h"
LeafValue root_input(void) { LeafValue input = {0}; return input; }
int root_value(LeafValue input) { return middle_value() + side_value() + ROOT_OFFSET + input.value; }
int root_ticks(void) { int a = middle_tick(); int b = side_tick(); return a * 10 + b; }
