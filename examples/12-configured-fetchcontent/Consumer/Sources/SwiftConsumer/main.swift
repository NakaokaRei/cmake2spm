import JSONSDK
import XMLSDK

precondition(json_answer() == 42 && xml_answer() == 43)

#if CHECK_PRIVATE_JSON
_ = cJSON_Version()
#endif

#if CHECK_PRIVATE_XML
let document = pugi.xml_document()
#endif
