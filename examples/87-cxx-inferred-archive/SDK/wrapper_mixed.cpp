#include "pugi_archive.hpp"
#include <pugixml.hpp>
#include <xxhash.h>

bool has_root() {
    pugi::xml_document doc;
    return doc.load_string("<root/>") && doc.child("root") &&
           XXH32("", 0, 0) == 0x02cc5d05u;
}
