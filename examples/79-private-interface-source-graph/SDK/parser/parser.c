#include <Parser.h>
#include <cJSON.h>
int parse_answer(void) {
    cJSON *value = cJSON_Parse("42");
    int result = value && cJSON_IsNumber(value) ? value->valueint : 0;
    cJSON_Delete(value);
    return result;
}
