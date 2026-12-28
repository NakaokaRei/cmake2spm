#include <beta/Beta.hpp>
#include <pugixml.hpp>
AlphaValue beta_value() { pugi::xml_document doc; return AlphaValue{alpha_answer() + (doc.load_string("<x/>") ? 1 : 0)}; }
