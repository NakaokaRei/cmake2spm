// swift-tools-version: 6.0
import PackageDescription
let package = Package(name:"Consumer",dependencies:[.package(path:"../binary-package")],targets:[.executableTarget(name:"CppProbe",dependencies:[.product(name:"RegistryProduct",package:"binary-package")]),.executableTarget(name:"SwiftProbe",dependencies:[.product(name:"RegistryProduct",package:"binary-package")])],cxxLanguageStandard:.cxx17)
