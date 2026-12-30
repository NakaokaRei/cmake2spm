import uv_a

var fired = 0
let loop = UnsafeMutablePointer<uv_loop_t>.allocate(capacity: 1)
let timer = UnsafeMutablePointer<uv_timer_t>.allocate(capacity: 1)
defer {
    loop.deallocate()
    timer.deallocate()
}
precondition(uv_loop_init(loop) == 0)
precondition(uv_timer_init(loop, timer) == 0)
precondition(uv_timer_start(timer, { handle in
    guard let handle else { fatalError("missing timer") }
    fired += 1
    uv_close(UnsafeMutableRawPointer(handle).assumingMemoryBound(to: uv_handle_t.self), nil)
}, 0, 0) == 0)
precondition(uv_run(loop, UV_RUN_DEFAULT) == 0)
precondition(uv_loop_close(loop) == 0 && fired == 1)
