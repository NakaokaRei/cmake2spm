#include <hidden/Hidden.hpp>
#include <detail/Detail.hpp>
int HiddenValue::get() const { return value; }
HiddenValue make_hidden_value() { return {detail_offset()}; }
int hidden_offset() { return make_hidden_value().get(); }
