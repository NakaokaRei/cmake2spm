// swift-tools-version: 6.0
import PackageDescription
let package = Package(name:"Consumer",dependencies:[.package(path:"../converted")],targets:[.executableTarget(name:"CProbe",dependencies:[.product(name:"hooks",package:"converted")]),.executableTarget(name:"SwiftProbe",dependencies:[.product(name:"hooks",package:"converted")])])
