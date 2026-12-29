#include "One.h"
#include "Two.h"
#include "Standalone.h"
int main(void) {
    return one_value() != 41 || two_value() != 42 || standalone_value() != 17;
}
