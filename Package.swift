// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "VespertineAC4",
    platforms: [.macOS(.v11), .iOS(.v14), .tvOS(.v14), .watchOS(.v7)],
    products: [
        .library(name: "Stageweft", targets: ["Stageweft"]),
        .library(name: "VespertineAC4", targets: ["VespertineAC4"]),
        .library(name: "CAC4", targets: ["CAC4"])
    ],
    targets: [
        .target(name: "CAC4", path: ".", sources: ["src"],
                publicHeadersPath: "include", cxxSettings: [.headerSearchPath("src"), .define("STAGEWEFT_EMBEDDED")]),
        .target(name: "Stageweft", dependencies: ["CAC4"], path: "swift/Sources"),
        .target(name: "VespertineAC4", dependencies: ["Stageweft"], path: "swift/Compatibility"),
        .testTarget(name: "AC4Tests", dependencies: ["VespertineAC4", "Stageweft"], path: "swift/Tests")
    ],
    cxxLanguageStandard: .cxx20
)
