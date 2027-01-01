#include "pugi_lower.hpp"
bool has_model(const pugi::xml_document &doc) { return !!doc.child("model"); }
