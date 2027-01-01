#include "pugi_lower.hpp"
#include <model_version.h>
int model_version(const pugi::xml_document &doc) {
    return doc.child("model") ? MODEL_VERSION : 0;
}
