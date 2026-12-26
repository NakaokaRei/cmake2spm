#pragma once
struct HiddenValue { int value; int get() const; };
HiddenValue make_hidden_value();
int hidden_offset();
