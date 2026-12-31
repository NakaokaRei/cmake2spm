// swift-tools-version: 5.9
// Generated from CMake File API. Do not edit by hand.
import PackageDescription

let package = Package(
    name: "uv_a",
    products: [.library(name: "uv_a", targets: ["uv_a"])],
    targets: [
        .target(
            name: "uv_a",
            path: ".",
            sources: ["src/fs-poll.c", "src/idna.c", "src/inet.c", "src/random.c", "src/strscpy.c", "src/strtok.c", "src/thread-common.c", "src/threadpool.c", "src/timer.c", "src/unix/async.c", "src/unix/core.c", "src/unix/dl.c", "src/unix/fs.c", "src/unix/getaddrinfo.c", "src/unix/getnameinfo.c", "src/unix/linux.c", "src/unix/loop-watcher.c", "src/unix/loop.c", "src/unix/pipe.c", "src/unix/poll.c", "src/unix/process.c", "src/unix/procfs-exepath.c", "src/unix/proctitle.c", "src/unix/random-devurandom.c", "src/unix/random-getrandom.c", "src/unix/random-sysctl-linux.c", "src/unix/signal.c", "src/unix/stream.c", "src/unix/tcp.c", "src/unix/thread.c", "src/unix/tty.c", "src/unix/udp.c", "src/uv-common.c", "src/uv-data-getter-setters.c", "src/version.c"],
            publicHeadersPath: "SwiftPMHeaders/uv_a",
            cSettings: [.headerSearchPath("include"), .headerSearchPath("src"), .define("_FILE_OFFSET_BITS", to: "64"), .define("_GNU_SOURCE"), .define("_LARGEFILE_SOURCE"), .define("_POSIX_C_SOURCE", to: "200112"), .unsafeFlags(["-fvisibility=hidden", "-fno-strict-aliasing"])],
            linkerSettings: [.linkedLibrary("pthread", .when(platforms: [.linux])), .linkedLibrary("dl"), .linkedLibrary("rt", .when(platforms: [.linux])), .linkedLibrary("m")]
        )
    ],
    cLanguageStandard: .gnu11
)
