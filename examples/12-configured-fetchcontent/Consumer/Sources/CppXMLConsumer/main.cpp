#include <XMLSDK.hpp>
#if __has_include(<pugixml.hpp>)
#error PRIVATE pugixml headers must not escape
#endif
int main() { return xml_answer() == 43 ? 0 : 1; }
