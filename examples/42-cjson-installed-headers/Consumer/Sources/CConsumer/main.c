#include <cJSON.h>

int main(void) {
    cJSON *document = cJSON_Parse("[123]");
    if (!document) return 1;
    cJSON *value = cJSON_GetArrayItem(document, 0);
    int status = !value || value->valueint != 123;
    cJSON_Delete(document);
    return status;
}
