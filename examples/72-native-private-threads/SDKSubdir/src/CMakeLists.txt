add_library(ThreadedWorker STATIC worker.cpp)
target_include_directories(ThreadedWorker PUBLIC include)
target_link_libraries(ThreadedWorker PRIVATE Threads::Threads)
set_target_properties(ThreadedWorker PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
