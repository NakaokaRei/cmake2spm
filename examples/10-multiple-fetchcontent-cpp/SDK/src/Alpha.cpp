#include "Alpha.hpp"
#include <pugixml.hpp>
int answerAlpha() { pugi::xml_document doc; return doc.load_string("<x/>") ? 42 : 0; }
