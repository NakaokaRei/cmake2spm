import RootA
import RootB
import Hidden
import Detail
let input = make_input()
precondition(a_value(input) == 42 && b_value(input) == 43 && make_hidden_value().get() == 2 && detail_offset() == 2)
