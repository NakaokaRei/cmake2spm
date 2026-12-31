add_library(Lib5 STATIC lib5.c)
target_include_directories(Lib5 PUBLIC include)
target_link_libraries(Lib5 PRIVATE Lib4)
