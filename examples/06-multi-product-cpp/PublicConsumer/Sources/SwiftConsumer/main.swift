#if canImport(Detail)
#error("Detail facade must stay private unless selected")
#endif
import RootA
import RootB
import Shared
#if canImport(Hidden)
#error("Unselected PRIVATE facade became importable")
#endif
let input = make_input()
precondition(a_value(input) == 42 && b_value(input) == 43 && shared_value(input) == 42)

#if CHECK_PRIVATE_API
precondition(hidden_offset() == 2) // This must fail to compile.
#endif

#if CHECK_PRIVATE_DETAIL_API
precondition(detail_offset() == 2) // This must fail to compile.
#endif
