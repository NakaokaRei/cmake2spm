#include "WorkerB.h"
#include "WorkerA.h"

int b_answer() { return a_answer() + 23; }
