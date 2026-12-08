# Building

KDrop targets C++20, Rust 1.88+ (Cargo), Qt 6.6+, KDE Frameworks 6 (Kirigami, Notifications, StatusNotifierItem) and CMake 3.24+.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build

The build compiles the isolated Owly helper from its pinned Rust dependencies. Install the Qt 6, Kirigami 6, KDE Notifications, StatusNotifierItem and ECM development packages for your distribution, plus Cargo/Rust.

## Arch package

The prototype VCS package lives in packaging/. Run makepkg from that directory so its temporary source tree remains separate from the application's src/ directory. See docs/INSTALLATION.md.
