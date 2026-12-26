#if canImport(Detail)
#error("Detail facade must stay private unless selected")
#endif
import RootA
import RootB
import Hidden
let input = make_input()
precondition(a_value(input) == 42 && b_value(input) == 43 && make_hidden_value().get() == 2)

#if CHECK_PRIVATE_DETAIL_API
precondition(detail_offset() == 2) // This must fail to compile.
#endif
