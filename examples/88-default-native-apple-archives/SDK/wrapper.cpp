#include "pugi_archive.hpp"
#include <pugixml.hpp>

bool has_root() {
    pugi::xml_document doc;
    return doc.load_string("<root/>") && doc.child("root");
}
