#include <pugixml.hpp>

extern "C" int xml_adapter_value(const char *text) {
    pugi::xml_document document;
    if (!document.load_string(text)) return -1;
    return document.child("root").child("value").text().as_int(-1);
}
