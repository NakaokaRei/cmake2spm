#include <pugi_wrapper.hpp>
int main() {
    pugi::xml_document doc;
    return doc.load_string("<model/>") && parse_wrapper(doc) == 42 ? 0 : 1;
}
