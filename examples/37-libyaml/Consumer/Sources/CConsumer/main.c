#include <yaml.h>
#include <string.h>
int main(void) {
    const unsigned char input[] = "answer: 42\n";
    yaml_parser_t parser;
    yaml_document_t document;
    if (strcmp(yaml_get_version_string(), "0.2.5") || !yaml_parser_initialize(&parser)) return 1;
    yaml_parser_set_input_string(&parser, input, sizeof(input) - 1);
    int loaded = yaml_parser_load(&parser, &document);
    int good = 0;
    if (loaded) {
        yaml_node_t *root = yaml_document_get_root_node(&document);
        good = root && root->type == YAML_MAPPING_NODE;
        yaml_document_delete(&document);
    }
    yaml_parser_delete(&parser);
    return !good;
}
