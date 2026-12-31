#include <stdio.h>
int one(void);
int main(void) { printf("%d\n", one()); return one() != 42; }
