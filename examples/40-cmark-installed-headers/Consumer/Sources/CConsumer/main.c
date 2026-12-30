#include <cmark.h>
#include <string.h>
int main(void) {
    const char *input = "## Swift package";
    cmark_node *doc = cmark_parse_document(input, strlen(input), 0);
    if (!doc) return 1;
    cmark_node *heading = cmark_node_first_child(doc);
    int ok = heading && cmark_node_get_heading_level(heading) == 2;
    cmark_node_free(doc);
    return !ok;
}
