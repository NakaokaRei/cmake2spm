cmake_minimum_required(VERSION 4.5)
project(MultiProductCppSDK LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20 CACHE STRING "ISO C++ standard")
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF) # This example uses ordinary C++ headers, not C++ modules.

add_library(Hidden STATIC hidden/src/Hidden.cpp)
target_include_directories(Hidden PUBLIC hidden/include)

add_library(Shared STATIC shared/src/Shared.cpp)
target_include_directories(Shared PUBLIC shared/include)
target_link_libraries(Shared PRIVATE Hidden)

add_library(RootA STATIC roota/src/RootA.cpp)
target_include_directories(RootA PUBLIC roota/include)
target_link_libraries(RootA PUBLIC Shared)

add_library(RootB STATIC rootb/src/RootB.cpp)
target_include_directories(RootB PUBLIC rootb/include)
target_link_libraries(RootB PUBLIC Shared)
