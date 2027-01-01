#include "pugi_wrapper.hpp"
#include <offset.hpp>
#include <Side.h>
int parse_wrapper(const pugi::xml_document &doc) { return has_model(doc) ? side_value() + offset_value() : 0; }
