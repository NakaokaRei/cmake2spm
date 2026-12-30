import jansson

let document = json_loads(#"{"answer":42}"#, 0, nil)!
defer { json_delete(document) }
precondition(json_integer_value(json_object_get(document, "answer")) == 42)
