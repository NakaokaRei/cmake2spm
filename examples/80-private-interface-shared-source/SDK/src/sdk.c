#include <SDK.h>
#include <Hash.h>
#include <Json.h>
#if __has_include(<xxhash.h>) || __has_include(<cJSON.h>) || __has_include(<Parser.h>)
#error Transitive PRIVATE implementation headers leaked
#endif
int sdk_answer(void) { return hash_valid() ? json_answer() : 0; }
