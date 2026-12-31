#include <libxml/parser.h>
#include <libxml/xpath.h>
#include <pthread.h>
#include <string.h>

static void *parse(void *result) {
    const char xml[] = "<root><n>19</n><n>23</n></root>";
    xmlDocPtr doc = xmlReadMemory(xml, (int)strlen(xml), "memory.xml", NULL, XML_PARSE_NONET);
    if (!doc) return NULL;
    xmlXPathContextPtr context = xmlXPathNewContext(doc);
    xmlXPathObjectPtr value = context ? xmlXPathEvalExpression(BAD_CAST "sum(/root/n)", context) : NULL;
    *(int *)result = value && value->type == XPATH_NUMBER && value->floatval == 42.0;
    xmlXPathFreeObject(value);
    xmlXPathFreeContext(context);
    xmlFreeDoc(doc);
    return NULL;
}

int main(void) {
    xmlInitParser();
    if (!xmlHasFeature(XML_WITH_THREAD)) return 1;
    pthread_t threads[2];
    int passed[2] = {0, 0};
    if (pthread_create(&threads[0], NULL, parse, &passed[0])) return 2;
    if (pthread_create(&threads[1], NULL, parse, &passed[1])) {
        pthread_join(threads[0], NULL);
        return 3;
    }
    if (pthread_join(threads[0], NULL) || pthread_join(threads[1], NULL)) return 4;
    xmlCleanupParser();
    return !(passed[0] && passed[1]);
}
