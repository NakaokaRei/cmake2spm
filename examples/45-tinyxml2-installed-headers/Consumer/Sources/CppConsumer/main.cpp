#include <tinyxml2.h>

int main() {
    tinyxml2::XMLDocument document;
    if (document.Parse("<answer value='42'/>") != tinyxml2::XML_SUCCESS) return 1;
    const auto* root = document.RootElement();
    return root && root->IntAttribute("value") == 42 ? 0 : 2;
}
