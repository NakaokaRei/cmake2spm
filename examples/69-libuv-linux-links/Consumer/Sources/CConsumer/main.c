#include <uv.h>

static int fired;
static void on_timer(uv_timer_t *timer) {
    ++fired;
    uv_close((uv_handle_t *)timer, NULL);
}
int main(void) {
    uv_loop_t loop;
    uv_timer_t timer;
    if (uv_loop_init(&loop) || uv_timer_init(&loop, &timer)) return 1;
    if (uv_timer_start(&timer, on_timer, 0, 0)) return 2;
    if (uv_run(&loop, UV_RUN_DEFAULT) || uv_loop_close(&loop)) return 3;
    return fired != 1;
}
