cmake_minimum_required(VERSION 4.5)
project(ThreadedWorker LANGUAGES CXX)
find_package(Threads REQUIRED)
add_subdirectory(src)
