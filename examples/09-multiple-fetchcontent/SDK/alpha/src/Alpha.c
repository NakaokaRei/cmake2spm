#include <alpha/Alpha.h>
#include <cJSON.h>
int alpha_answer(void) {
    cJSON *parsed = cJSON_Parse("{\"answer\":42}");
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(parsed, "answer");
    int answer = cJSON_IsNumber(item) ? item->valueint : -1;
    cJSON_Delete(parsed);
    return answer;
}
