#include <pugi_archive.hpp>
#include <Standalone.hpp>

int main() { return has_root() && standalone_value() == 37 ? 0 : 1; }
