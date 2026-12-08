cmake_minimum_required(VERSION 3.24)
project(KDrop VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2)
find_package(KF6Kirigami 6.0 REQUIRED)

qt_add_executable(kdrop src/main.cpp)
qt_add_qml_module(kdrop
    URI com.github.EmkaczLabs.KDrop
    VERSION 1.0
    QML_FILES qml/Main.qml
    RESOURCE_PREFIX /qt/qml
)

target_link_libraries(kdrop PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2
    KF6::Kirigami
)

install(TARGETS kdrop ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES data/com.github.EmkaczLabs.KDrop.desktop DESTINATION ${KDE_INSTALL_APPDIR})
