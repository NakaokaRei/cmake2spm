#include "ThreadedWorker.h"
#include <pthread.h>
#include <thread>
#include <time.h>

int threaded_answer(void) {
    int answer = 0;
    std::thread worker([&] {
        timespec value{};
        auto self = pthread_self();
        if (clock_gettime(CLOCK_REALTIME, &value) == 0 && value.tv_sec > 0 &&
            pthread_equal(self, pthread_self())) answer = 42;
    });
    worker.join();
    return answer;
}
