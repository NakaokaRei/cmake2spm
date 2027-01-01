#include "pugi_wrapper.hpp"
#include <pugixml.hpp>
#include <offset.hpp>
int parse_wrapper() {
    pugi::xml_document doc;
    return doc.load_string("<model/>") ? 40 + offset_value() : 0;
}
