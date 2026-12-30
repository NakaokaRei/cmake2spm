import cbor

let input: [UInt8] = [0x18, 42]
var result = cbor_load_result()
var item = cbor_load(input, input.count, &result)
precondition(item != nil && result.read == input.count)
defer { cbor_decref(&item) }
precondition(cbor_get_int(item) == 42)
