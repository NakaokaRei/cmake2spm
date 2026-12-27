#include <sdk/SDK.h>

int main(void) {
    SDKValue input = {41};
    return sdk_answer(input).value == 42 ? 0 : 1;
}
