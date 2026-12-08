# Installation

There is no tagged stable release yet. The application is early development and has not been verified against a physical Apple device. Test transfers only with files and devices you control.

Development builds are described in BUILDING.md. The Arch VCS package compiles the Owly helper and installs KDrop's desktop integration.

A development VCS package recipe is provided under packaging/. Build it from that directory, never from the repository root, because makepkg uses its local src directory for its own source checkout.

    cd packaging
    makepkg -si

The package is named kdrop-git and tracks the public main branch. It installs the Dolphin “Send with KDrop” service menu. The release workflow creates reviewed draft packages from tags.
