#include <omega/Omega.hpp>
#include <pugixml.hpp>
AlphaValue omega_value() { pugi::xml_document doc; return AlphaValue{doc.load_string("<x/>") ? gamma_answer() + delta_answer() : 0}; }
