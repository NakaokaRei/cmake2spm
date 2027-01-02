#include <RawZlibSDK.h>

int main(void) { return zlib_round_trip() != 42; }
