import json_c

let root = json_tokener_parse(#"{"outer":{"answer":42}}"#)!
defer { _ = json_object_put(root) }
var value: OpaquePointer?
precondition(json_pointer_get(root, "/outer/answer", &value) == 0)
precondition(json_object_get_int(value) == 42)
