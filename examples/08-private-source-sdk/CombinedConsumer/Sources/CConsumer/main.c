#include <sdk/SDK.h>
#include <transform/Transform.h>
#include <detail/Detail.h>
int main(void) {
    return sdk_answer(41) == 42 && transform_answer(41) == 42 && detail_offset() == 1 ? 0 : 1;
}
