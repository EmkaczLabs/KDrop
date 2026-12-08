# Arch VCS package

This recipe creates `kdrop-git` from the public `main` branch. It is a development package for the current scaffold, not a stable release. Owly is an optional dependency because the current app's diagnostics page can report that it is unavailable; no radio is activated by KDrop.

Build from this directory:

    makepkg -si

Do not run makepkg from the repository root. Arch makepkg uses a directory named `src/` beneath its start directory for source checkout and cleanup, which would collide with KDrop's C++ source tree when started at the repository root.
