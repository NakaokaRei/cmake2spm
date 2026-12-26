import RootA
import RootB
import Hidden
let input = SharedInput(value: 40)
precondition(a_value(input) == 42 && b_value(input) == 43 && hidden_offset() == 2)
