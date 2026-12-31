#include "WorkerA.h"
#include "WorkerB.h"
#include "WorkerC.h"
int main() { return a_answer() == 19 && b_answer() == 42 && c_answer() == 43 ? 0 : 1; }
