set(API_VALUE 40)
configure_file(api_config.h.in "${PROJECT_BINARY_DIR}/api_config.h" @ONLY)
INSTALL(FILES api.h "${PROJECT_BINARY_DIR}/api_config.h" DESTINATION include)
