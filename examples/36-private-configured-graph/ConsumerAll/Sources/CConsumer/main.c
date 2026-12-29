#include <root_api.h>
#include <middle_api.h>
#include <leaf_api.h>
int main(void) { return root_value()!=42 || middle_value()!=41 || leaf_value()!=40; }
