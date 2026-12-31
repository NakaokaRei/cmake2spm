add_library(Lib4 STATIC lib4.c)
target_include_directories(Lib4 PUBLIC include)
target_link_libraries(Lib4 PRIVATE Lib3)
