#pragma once
struct SharedInput { int value; constexpr int get() const { return value; } };
int shared_value(SharedInput input);
