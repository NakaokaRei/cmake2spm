import cjson

let document = cJSON_Parse("[123]")!
defer { cJSON_Delete(document) }
precondition(cJSON_GetArrayItem(document, 0).pointee.valueint == 123)
