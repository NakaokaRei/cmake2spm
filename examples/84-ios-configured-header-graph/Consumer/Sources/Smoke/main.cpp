#include <pugi_wrapper.hpp>
int main() {
    pugi::xml_document doc;
    return doc.load_string("<model/>") && model_version(doc) == 42 &&
           parse_wrapper() == 42 ? 0 : 1;
}
