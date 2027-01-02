// swift-tools-version: 6.0
import PackageDescription
let package = Package(name:"ConvertedConsumer",dependencies:[.package(path:"../converted")],targets:[.executableTarget(name:"CppProbe",dependencies:[.product(name:"registry",package:"converted")]),.executableTarget(name:"SwiftProbe",dependencies:[.product(name:"registry",package:"converted")])],cxxLanguageStandard:.cxx17)
