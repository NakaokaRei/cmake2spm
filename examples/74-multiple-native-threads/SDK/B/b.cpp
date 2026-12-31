#include "WorkerB.h"
#include <thread>
int b_answer() {
    int answer = 0;
    std::thread worker([&] { answer = 23; });
    worker.join();
    return answer;
}
