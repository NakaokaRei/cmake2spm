import yaml
func checkYAML() {
    var major: Int32 = 0
    var minor: Int32 = 0
    var patch: Int32 = 0
    yaml_get_version(&major, &minor, &patch)
    precondition(major == 0 && minor == 2 && patch == 5)
    var parser = yaml_parser_t()
    precondition(yaml_parser_initialize(&parser) != 0)
    defer { yaml_parser_delete(&parser) }
    let input = Array("answer: 42\n".utf8)
    input.withUnsafeBufferPointer { buffer in
        yaml_parser_set_input_string(&parser, buffer.baseAddress!, buffer.count)
        var document = yaml_document_t()
        precondition(yaml_parser_load(&parser, &document) != 0)
        defer { yaml_document_delete(&document) }
        precondition(yaml_document_get_root_node(&document).pointee.type == YAML_MAPPING_NODE)
    }
}
checkYAML()
