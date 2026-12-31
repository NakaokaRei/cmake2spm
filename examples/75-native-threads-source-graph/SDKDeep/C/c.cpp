#include "WorkerC.h"
#include "WorkerB.h"
#include <thread>

int c_answer() {
    int extra = 0;
    std::thread worker([&] { extra = 1; });
    worker.join();
    return b_answer() + extra;
}
