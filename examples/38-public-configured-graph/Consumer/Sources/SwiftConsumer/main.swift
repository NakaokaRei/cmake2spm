import Root
let input = root_input()
precondition(root_value(input) == 42)
#if CHECK_PRIVATE_CONFIG
let _ = LEAF_VALUE
let _ = MIDDLE_BONUS
let _ = ROOT_OFFSET
#endif
