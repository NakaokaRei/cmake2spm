import cmark
let markdown = "## Swift package"
let document = cmark_parse_document(markdown, markdown.utf8.count, 0)!
defer { cmark_node_free(document) }
precondition(cmark_node_get_heading_level(cmark_node_first_child(document)) == 2)
