// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "VespertineAC4",
    products: [
        .library(name: "VespertineAC4", targets: ["VespertineAC4"]),
        .library(name: "CAC4", targets: ["CAC4"])
    ],
    targets: [
        .target(name: "CAC4", path: ".", sources: ["src"],
                publicHeadersPath: "include", cxxSettings: [.headerSearchPath("src")]),
        .target(name: "VespertineAC4", dependencies: ["CAC4"], path: "swift/Sources"),
        .testTarget(name: "AC4Tests", dependencies: ["VespertineAC4", "CAC4"], path: "swift/Tests")
    ],
    cxxLanguageStandard: .cxx20
)
