#include <root_api.h>
#ifdef LEAF_VALUE
#error Private generated header was exported
#endif
#ifdef MIDDLE_BONUS
#error Private generated header was exported
#endif
#ifdef ROOT_OFFSET
#error Private generated header was exported
#endif
#ifdef SIDE_OFFSET
#error Private generated header was exported
#endif
int main(void) {
    LeafValue input = {0};
    return root_value(input) != 42 || leaf_value() != 40 || root_ticks() != 12;
}
