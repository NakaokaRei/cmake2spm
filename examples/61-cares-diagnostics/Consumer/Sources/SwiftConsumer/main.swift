import c_ares

precondition(ares_library_init(Int32(ARES_LIB_INIT_ALL)) == Int32(ARES_SUCCESS.rawValue))
defer { ares_library_cleanup() }

var record: OpaquePointer?
precondition(ares_dns_record_create(&record, 42, 0, ARES_OPCODE_QUERY, ARES_RCODE_NOERROR) == ARES_SUCCESS)
defer { ares_dns_record_destroy(record) }
precondition(ares_dns_record_query_add(record, "example.test", ARES_REC_TYPE_A, ARES_CLASS_IN) == ARES_SUCCESS)
var wire: UnsafeMutablePointer<UInt8>?
var length = 0
precondition(ares_dns_write(record, &wire, &length) == ARES_SUCCESS && length > 12)
defer { ares_free_string(wire) }
var decoded: OpaquePointer?
precondition(ares_dns_parse(wire, length, 0, &decoded) == ARES_SUCCESS)
defer { ares_dns_record_destroy(decoded) }
var name: UnsafePointer<CChar>?
var type = ARES_REC_TYPE_AAAA
var qclass = ARES_CLASS_IN
precondition(ares_dns_record_query_get(decoded, 0, &name, &type, &qclass) == ARES_SUCCESS)
precondition(ares_dns_record_get_id(decoded) == 42 && type == ARES_REC_TYPE_A && qclass == ARES_CLASS_IN)
precondition(name.map { String(cString: $0) } == "example.test")
