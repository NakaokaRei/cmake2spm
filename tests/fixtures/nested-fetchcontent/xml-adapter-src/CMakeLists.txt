cmake_minimum_required(VERSION 4.2)
project(XmlAdapter LANGUAGES CXX)
include(FetchContent)
FetchContent_Declare(xml_vendor
    URL "https://codeload.github.com/zeux/pugixml/tar.gz/refs/tags/v1.15"
    URL_HASH SHA256=b39647064d9e28297a34278bfb897092bf33b7c487906ddfc094c9e8868bddcb
)
FetchContent_MakeAvailable(xml_vendor)
add_library(XmlAdapter STATIC xml_adapter.cpp)
target_link_libraries(XmlAdapter PRIVATE pugixml::static)
