#include <cJSON_Utils.h>

int main(void) {
    cJSON *document = cJSON_Parse("{\"answer\":42}");
    if (!document) return 1;
    cJSON *value = cJSONUtils_GetPointer(document, "/answer");
    int status = !value || value->valueint != 42;
    cJSON_Delete(document);
    return status;
}
