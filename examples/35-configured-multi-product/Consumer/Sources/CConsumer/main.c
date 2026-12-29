#include <left_api.h>
#include <right_api.h>
#include <plain_api.h>
int main(void) {
    return LEFT_CONFIGURED_VALUE != 17 || RIGHT_CONFIGURED_VALUE != 23 ||
        left_answer() + right_answer() + plain_answer() != 42;
}
