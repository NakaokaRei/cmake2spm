#include "Beta.hpp"
#include <pugixml.hpp>
int answerBeta() { pugi::xml_document doc; return doc.load_string("<x/>") ? 43 : 0; }
