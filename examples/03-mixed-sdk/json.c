#include <cJSON.h>
int sdk_json(void) { return cJSON_Version()[0] == 49 ? 1 : 0; }
