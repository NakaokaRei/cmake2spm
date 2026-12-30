#include <jansson.h>

int main(void) {
    json_t *document = json_loads("{\"answer\":42}", 0, NULL);
    if (!document) return 1;
    int status = json_integer_value(json_object_get(document, "answer")) != 42;
    json_decref(document);
    return status;
}
