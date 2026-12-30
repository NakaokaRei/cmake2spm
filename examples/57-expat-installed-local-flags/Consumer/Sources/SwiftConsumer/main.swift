import expat
let parser = XML_ParserCreate(nil)!
defer { XML_ParserFree(parser) }
let input = "<root>hello</root>"
let result = input.withCString { XML_Parse(parser, $0, Int32(input.utf8.count), 1) }
precondition(result == XML_STATUS_OK && XML_CONTEXT_BYTES > 0)
