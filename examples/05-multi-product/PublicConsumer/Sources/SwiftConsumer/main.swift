import RootA
import RootB
import Shared
#if canImport(Hidden)
#error("Unselected PRIVATE product became importable")
#endif

let input = SharedInput(value: 40)
precondition(a_value(input) == 42)
precondition(b_value(input) == 43)
precondition(shared_value(input) == 42)
