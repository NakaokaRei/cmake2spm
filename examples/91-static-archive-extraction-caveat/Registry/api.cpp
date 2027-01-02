#include "registry.h"
static int current = 42;
int value(void) { return current; }
void set_value(int v) { current = v; }
