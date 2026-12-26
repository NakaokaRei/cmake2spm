#include <shared/Input.h>
#include <hidden/Hidden.h>
int shared_value(SharedInput input) { return input.value + hidden_offset(); }
