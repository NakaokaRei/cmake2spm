#include <Json.h>
#include <Parser.h>
#if __has_include(<cJSON.h>)
#error Transitive PRIVATE implementation headers leaked
#endif
int json_answer(void) { return parse_answer(); }
