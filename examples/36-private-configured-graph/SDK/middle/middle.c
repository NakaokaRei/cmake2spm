#include <middle_api.h>
#include <leaf_api.h>
#include <config.h>
int middle_value(void) { return leaf_value() + MIDDLE_VALUE; }
