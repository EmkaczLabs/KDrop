# Arch VCS package

This recipe creates `kdrop-git` from the public `main` branch. It is a development package, not a stable release. The Owly service and compatible radio backend are optional system dependencies; KDrop does not install them. Radio operations require explicit action in the application and are limited to leases KDrop owns.

Build from this directory:

    makepkg -si

Do not run makepkg from the repository root. Arch makepkg uses a directory named `src/` beneath its start directory for source checkout and cleanup, which would collide with KDrop's C++ source tree when started at the repository root.

The recipe builds the Rust helper for the target triple baseline. CMake removes host package-manager compiler and Rust tuning flags from Cargo's environment so the helper does not inherit LTO objects from the C toolchain or CPU-specific instructions from the build host.
