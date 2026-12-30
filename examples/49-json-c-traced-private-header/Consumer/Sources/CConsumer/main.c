#include <json.h>

int main(void) {
    struct json_object *root = json_tokener_parse("{\"outer\":{\"answer\":42}}");
    if (!root) return 1;
    struct json_object *value = NULL;
    const int status = json_pointer_get(root, "/outer/answer", &value) != 0 ||
                       json_object_get_int(value) != 42;
    json_object_put(root);
    return status;
}
