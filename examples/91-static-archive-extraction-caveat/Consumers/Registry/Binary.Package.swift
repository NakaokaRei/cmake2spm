// swift-tools-version: 6.2
import PackageDescription
let package = Package(name:"RegistryBinary", products:[.library(name:"RegistryProduct", targets:["Registry"])],targets:[.binaryTarget(name:"Registry",path:"Registry.artifactbundle")])
