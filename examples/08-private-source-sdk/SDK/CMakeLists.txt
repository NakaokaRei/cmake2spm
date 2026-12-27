cmake_minimum_required(VERSION 4.5)
project(PrivateSourceSDK LANGUAGES C)

add_library(Detail STATIC detail/src/Detail.c)
target_include_directories(Detail PUBLIC detail/include)

add_library(Transform STATIC transform/src/Transform.c)
target_include_directories(Transform PUBLIC transform/include)
target_link_libraries(Transform PRIVATE Detail)

add_library(SDK STATIC sdk/src/SDK.c)
target_include_directories(SDK PUBLIC sdk/include)
target_link_libraries(SDK PRIVATE Transform)
