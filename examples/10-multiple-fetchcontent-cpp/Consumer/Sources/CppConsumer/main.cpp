#include <Alpha.hpp>
#include <Beta.hpp>

#if __has_include(<pugixml.hpp>)
#error PRIVATE pugixml headers must not be exposed
#endif

int main() { return answerAlpha() == 42 && answerBeta() == 43 ? 0 : 1; }
