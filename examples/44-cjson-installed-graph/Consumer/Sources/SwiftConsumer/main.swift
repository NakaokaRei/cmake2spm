import cjson
import cjson_utils

let document = cJSON_Parse(#"{"answer":42}"#)!
defer { cJSON_Delete(document) }
precondition(cJSONUtils_GetPointer(document, "/answer").pointee.valueint == 42)
