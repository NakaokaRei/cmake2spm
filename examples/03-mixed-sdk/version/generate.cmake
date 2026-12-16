# The example also ships this output so SwiftPM does not have to run the utility.
file(WRITE "${CMAKE_CURRENT_LIST_DIR}/version.h" "#define SDK_VERSION 1\n")
file(WRITE "${CMAKE_CURRENT_LIST_DIR}/generator-ran.txt" "unexpected generator execution\n")
