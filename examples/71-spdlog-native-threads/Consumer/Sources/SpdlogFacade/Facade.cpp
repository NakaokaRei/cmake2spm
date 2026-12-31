#include "SpdlogFacade.h"
#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>
#include <sstream>
#include <thread>

#ifdef SPDLOG_HEADER_ONLY
#error "This consumer must link the compiled spdlog library."
#endif

int spdlog_threaded_answer(void) {
    std::ostringstream output;
    auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(output);
    spdlog::logger logger("worker", sink);
    logger.set_pattern("%v");
    std::thread worker([&] { logger.info("answer {}", 42); });
    worker.join();
    logger.flush();
    return output.str() == "answer 42\n" ? 42 : 0;
}
