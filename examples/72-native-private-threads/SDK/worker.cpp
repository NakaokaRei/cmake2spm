#include "ThreadedWorker.h"
#include <thread>

int threaded_answer(void) {
    int answer = 0;
    std::thread worker([&] { answer = 42; });
    worker.join();
    return answer;
}
