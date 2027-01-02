#include "hooks.h"
__attribute__((weak)) int hook(void) { return 42; }
int value(void) { return hook(); }
