import LibXml2

precondition(xmlHasFeature(XML_WITH_THREAD) != 0)

let xml = "<root><n>19</n><n>23</n></root>"
guard let doc = xmlReadMemory(xml, Int32(xml.utf8.count), "memory.xml", nil, Int32(XML_PARSE_NONET.rawValue)) else {
    fatalError("XML parse failed")
}
defer { xmlFreeDoc(doc) }
guard let context = xmlXPathNewContext(doc) else { fatalError("XPath context failed") }
defer { xmlXPathFreeContext(context) }
let query = Array("sum(/root/n)".utf8) + [0]
guard let value = xmlXPathEvalExpression(query, context) else { fatalError("XPath evaluation failed") }
defer { xmlXPathFreeObject(value) }
precondition(value.pointee.type == XPATH_NUMBER && value.pointee.floatval == 42.0)
