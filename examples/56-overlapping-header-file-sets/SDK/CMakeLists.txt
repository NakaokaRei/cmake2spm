cmake_minimum_required(VERSION 4.5)
project(MembershipSDK LANGUAGES C)
option(REVERSE_FILE_SETS "Declare the private set first" OFF)

add_library(MembershipSDK STATIC value.c)
if(REVERSE_FILE_SETS)
    target_sources(MembershipSDK PRIVATE FILE_SET implementation TYPE HEADERS
        BASE_DIRS include FILES include/Public.h include/Private.h)
    target_sources(MembershipSDK PUBLIC FILE_SET api TYPE HEADERS
        BASE_DIRS include FILES include/Public.h)
else()
    target_sources(MembershipSDK PUBLIC FILE_SET api TYPE HEADERS
        BASE_DIRS include FILES include/Public.h)
    target_sources(MembershipSDK PRIVATE FILE_SET implementation TYPE HEADERS
        BASE_DIRS include FILES include/Public.h include/Private.h)
endif()
install(TARGETS MembershipSDK FILE_SET api DESTINATION include)
