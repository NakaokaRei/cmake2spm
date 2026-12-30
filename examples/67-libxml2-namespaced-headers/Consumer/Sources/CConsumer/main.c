#include <libxml/parser.h>
#include <libxml/xpath.h>
#include <string.h>

int main(void) {
    const char xml[] = "<root><n>19</n><n>23</n></root>";
    xmlDocPtr doc = xmlReadMemory(xml, (int)strlen(xml), "memory.xml", NULL, XML_PARSE_NONET);
    if (!doc) return 1;
    xmlXPathContextPtr context = xmlXPathNewContext(doc);
    xmlXPathObjectPtr value = context ? xmlXPathEvalExpression(BAD_CAST "sum(/root/n)", context) : NULL;
    int passed = value && value->type == XPATH_NUMBER && value->floatval == 42.0;
    xmlXPathFreeObject(value);
    xmlXPathFreeContext(context);
    xmlFreeDoc(doc);
    return !passed;
}
