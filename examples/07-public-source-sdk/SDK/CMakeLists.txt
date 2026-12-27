cmake_minimum_required(VERSION 4.5)
project(PublicSourceSDK LANGUAGES C)

add_library(Value STATIC value/src/Value.c)
target_include_directories(Value PUBLIC value/include)

add_library(Transform STATIC transform/src/Transform.c)
target_include_directories(Transform PUBLIC transform/include)
target_link_libraries(Transform PUBLIC Value)

add_library(SDK STATIC sdk/src/SDK.c)
target_include_directories(SDK PUBLIC sdk/include)
target_link_libraries(SDK PUBLIC Transform)
