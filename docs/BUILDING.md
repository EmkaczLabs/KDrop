# Building

KDrop targets C++20, Qt 6.6+, KDE Frameworks 6, Kirigami 6 and CMake 3.24+.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build

The initial scaffold is under active development; package names vary by distribution. Arch Linux dependency and packaging instructions will be added after the executable and runtime dependencies stabilize.
