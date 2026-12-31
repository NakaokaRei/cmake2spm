#include "WorkerA.h"
#include <thread>
int a_answer() {
    int answer = 0;
    std::thread worker([&] { answer = 19; });
    worker.join();
    return answer;
}
