import Omega
precondition(omega_value().value == 85)
#if CHECK_PRIVATE_API
#if canImport(pugixml_static)
import pugixml_static
#endif
_ = pugi.xml_document()
#endif
