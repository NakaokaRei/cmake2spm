#include "XMLSDK.hpp"
#include <pugixml.hpp>
int xml_answer() {
    pugi::xml_document doc;
    return doc.load_string("<n>43</n>") ? doc.child("n").text().as_int() : 0;
}
