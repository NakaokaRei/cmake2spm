// swift-tools-version: 6.0
import PackageDescription
let package = Package(name:"Consumer",dependencies:[.package(path:"../binary-package")],targets:[.executableTarget(name:"CProbe",dependencies:[.product(name:"hooks",package:"binary-package")]),.executableTarget(name:"SwiftProbe",dependencies:[.product(name:"hooks",package:"binary-package")])])
