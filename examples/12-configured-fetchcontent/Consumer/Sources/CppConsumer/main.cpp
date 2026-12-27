#include <JSONSDK.h>
#include <XMLSDK.hpp>
#if __has_include(<cJSON.h>) || __has_include(<pugixml.hpp>)
#error PRIVATE fetched header escaped to C++ consumer
#endif
int main(){return json_answer()==42 && xml_answer()==43 ? 0 : 1;}
