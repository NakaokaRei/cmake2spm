import RootA
import RootB
import Shared
// SwiftPM can make a transitive implementation's empty Clang module
// importable. The private API must not be available in either mode.
#if REQUIRE_UNSELECTED_FACADE_HIDDEN && canImport(Hidden)
#error("Unselected PRIVATE facade became importable")
#endif
#if CHECK_PRIVATE_API && canImport(Hidden)
import Hidden
#endif

let input = SharedInput(value: 40)
precondition(a_value(input) == 42)
precondition(b_value(input) == 43)
precondition(shared_value(input) == 42)

#if CHECK_PRIVATE_API
precondition(hidden_offset() == 2) // This must fail to compile.
#endif
