#include "WorkerB.h"
#include "WorkerA.h"
#include <thread>

int b_answer() {
    int extra = 0;
    std::thread worker([&] { extra = 23; });
    worker.join();
    return a_answer() + extra;
}
