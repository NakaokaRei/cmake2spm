#include "pugi_wrapper.hpp"
int parse_wrapper() {
    pugi::xml_document doc;
    return doc.load_string("<model/>") ? model_version(doc) : 0;
}
