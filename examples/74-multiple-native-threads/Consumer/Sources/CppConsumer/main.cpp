#include "WorkerA.h"
#include "WorkerB.h"
int main() { return a_answer() + b_answer() == 42 ? 0 : 1; }
