#if canImport(Detail)
#error("Detail facade must stay private unless selected")
#endif
import Hidden
precondition(make_hidden_value().get() == 2)

#if CHECK_PRIVATE_DETAIL_API
precondition(detail_offset() == 2) // This must fail to compile.
#endif
