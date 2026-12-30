import utf8proc

let input: [UInt8] = [0x65, 0xcc, 0x81, 0]
let normalized = utf8proc_NFC(input)!
defer { utf8proc_free(normalized) }
precondition(normalized[0] == 0xc3 && normalized[1] == 0xa9 && normalized[2] == 0)
