#include "WorkerA.h"
#include "WorkerB.h"
int main() { return a_answer() == 19 && b_answer() == 42 ? 0 : 1; }
