#include <Parser.h>
#include <cJSON.h>
#include <xxhash.h>
int parse_answer(void) {
    cJSON *value = cJSON_Parse("42");
    int result = value && cJSON_IsNumber(value) ? value->valueint : 0;
    cJSON_Delete(value);
    return XXH32("abc", 3, 0) == 0x32d153ffU ? result : 0;
}
