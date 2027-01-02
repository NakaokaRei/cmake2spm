// swift-tools-version: 6.2
import PackageDescription
let package = Package(name:"HooksBinary", products:[.library(name:"hooks", targets:["Hooks"])],targets:[.binaryTarget(name:"Hooks",path:"Hooks.artifactbundle")])
