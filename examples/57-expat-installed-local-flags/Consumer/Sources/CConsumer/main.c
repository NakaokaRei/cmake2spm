#include <expat.h>
#include <expat_config.h>
#include <string.h>
static void XMLCALL start(void *data, const XML_Char *name, const XML_Char **attrs) {
    (void)attrs;
    if (strcmp(name, "root") == 0) ++*(int*)data;
}
int main(void) {
    int count = 0;
    XML_Parser p = XML_ParserCreate(NULL);
    if (!p) return 1;
    XML_SetUserData(p, &count);
    XML_SetStartElementHandler(p, start);
    const char *doc = "<root>hello</root>";
    int ok = XML_Parse(p, doc, (int)strlen(doc), 1) == XML_STATUS_OK;
    XML_ParserFree(p);
    return !(ok && count == 1 && XML_CONTEXT_BYTES > 0);
}
