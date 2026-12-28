#include <alpha/Alpha.hpp>
#include <pugixml.hpp>
int alpha_answer() {
    pugi::xml_document xml;
    return xml.load_string("<answer>42</answer>") ? xml.child("answer").text().as_int() : 0;
}
