#include <beta/Beta.h>
#include <cJSON.h>
int beta_answer(void) {
    cJSON *parsed = cJSON_Parse("{\"answer\":43}");
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(parsed, "answer");
    int answer = cJSON_IsNumber(item) ? item->valueint : -1;
    cJSON_Delete(parsed);
    return answer;
}
