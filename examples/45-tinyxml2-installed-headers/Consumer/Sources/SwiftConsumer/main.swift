import tinyxml2

var value: CInt = 0
precondition("42".withCString { tinyxml2.XMLUtil.ToInt($0, &value) })
precondition(value == 42)
