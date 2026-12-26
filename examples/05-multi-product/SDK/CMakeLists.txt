cmake_minimum_required(VERSION 4.5)
project(MultiProductSDK LANGUAGES C)

add_library(Hidden STATIC hidden/src/Hidden.c)
target_include_directories(Hidden PUBLIC hidden/include)

add_library(Shared STATIC shared/src/Shared.c)
target_include_directories(Shared PUBLIC shared/include)
target_link_libraries(Shared PRIVATE Hidden)

add_library(RootA STATIC roota/src/RootA.c)
target_include_directories(RootA PUBLIC roota/include)
target_link_libraries(RootA PUBLIC Shared)

add_library(RootB STATIC rootb/src/RootB.c)
target_include_directories(RootB PUBLIC rootb/include)
target_link_libraries(RootB PUBLIC Shared)
