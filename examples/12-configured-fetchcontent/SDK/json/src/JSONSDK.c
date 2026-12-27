#include "JSONSDK.h"
#include "cJSON.h"
int json_answer(void) {
    cJSON *n=cJSON_Parse("42");
    int value=n ? n->valueint : 0;
    cJSON_Delete(n);
    return value;
}
