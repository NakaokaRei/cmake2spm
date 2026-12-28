add_library(Outer STATIC src/Outer.c)
target_include_directories(Outer PUBLIC include)
target_link_libraries(Outer PUBLIC Inner)
