#include <ares.h>
#include <string.h>

int main(void) {
    ares_dns_record_t *record = NULL, *decoded = NULL;
    unsigned char *wire = NULL;
    size_t length = 0;
    const char *name = NULL;
    ares_dns_rec_type_t type;
    ares_dns_class_t qclass;
    int success = 0;
    if (ares_library_init(ARES_LIB_INIT_ALL) != ARES_SUCCESS) return 1;
    if (ares_dns_record_create(&record, 42, 0, ARES_OPCODE_QUERY, ARES_RCODE_NOERROR) == ARES_SUCCESS &&
        ares_dns_record_query_add(record, "example.test", ARES_REC_TYPE_A, ARES_CLASS_IN) == ARES_SUCCESS &&
        ares_dns_write(record, &wire, &length) == ARES_SUCCESS && length > 12 &&
        ares_dns_parse(wire, length, 0, &decoded) == ARES_SUCCESS &&
        ares_dns_record_query_get(decoded, 0, &name, &type, &qclass) == ARES_SUCCESS) {
        success = ares_dns_record_get_id(decoded) == 42 && name &&
                  strcmp(name, "example.test") == 0 && type == ARES_REC_TYPE_A && qclass == ARES_CLASS_IN;
    }
    ares_free_string(wire);
    ares_dns_record_destroy(decoded);
    ares_dns_record_destroy(record);
    ares_library_cleanup();
    return !success;
}
