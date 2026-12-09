cmake_minimum_required(VERSION 3.24)
project(KDrop VERSION 0.1.0 LANGUAGES CXX)

find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs6)
include(KDECompilerSettings NO_POLICY_SCOPE)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 Widgets)
find_package(KF6Kirigami 6.0 REQUIRED)
find_package(KF6Notifications 6.0 REQUIRED)
find_package(KF6StatusNotifierItem 6.0 REQUIRED)
find_program(CARGO_EXECUTABLE cargo REQUIRED)
find_program(KDROP_LCONVERT_EXECUTABLE lconvert HINTS /usr/lib/qt6/bin REQUIRED)
find_program(KDROP_LRELEASE_EXECUTABLE lrelease HINTS /usr/lib/qt6/bin REQUIRED)
qt_policy(SET QTP0004 NEW)

set(KDROP_TRANSLATION_DIR "${CMAKE_CURRENT_BINARY_DIR}/i18n")
set(KDROP_TRANSLATION_QM_FILES)
foreach(language IN ITEMS en pl)
    if(language STREQUAL "pl")
        set(locale pl_PL)
    else()
        set(locale en_US)
    endif()
    set(po_file "${CMAKE_CURRENT_SOURCE_DIR}/po/${language}.po")
    set(ts_file "${KDROP_TRANSLATION_DIR}/kdrop_${language}.ts")
    set(qm_file "${KDROP_TRANSLATION_DIR}/kdrop_${language}.qm")
    list(APPEND KDROP_TRANSLATION_QM_FILES "${qm_file}")
    add_custom_command(
        OUTPUT "${qm_file}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${KDROP_TRANSLATION_DIR}"
        COMMAND "${KDROP_LCONVERT_EXECUTABLE}" -i "${po_file}" -o "${ts_file}"
            -target-language "${locale}"
        COMMAND "${KDROP_LRELEASE_EXECUTABLE}" "${ts_file}" -qm "${qm_file}"
        DEPENDS "${po_file}"
        VERBATIM
    )
    install(FILES "${qm_file}"
        DESTINATION "${KDE_INSTALL_LOCALEDIR}/${language}/LC_MESSAGES"
        RENAME kdrop.qm
    )
endforeach()
add_custom_target(kdrop-translations ALL DEPENDS ${KDROP_TRANSLATION_QM_FILES})

set(KDROP_CARGO_TARGET_DIR "${CMAKE_BINARY_DIR}/cargo-target")
set(KDROP_HELPER_CARGO_OUTPUT "${KDROP_CARGO_TARGET_DIR}/release/kdrop-backend")
set(KDROP_HELPER_OUTPUT "${CMAKE_BINARY_DIR}/kdrop-backend")
file(GLOB_RECURSE KDROP_BACKEND_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/backend/kdrop-backend/src/*.rs")
add_custom_command(
    OUTPUT "${KDROP_HELPER_OUTPUT}"
    # Keep host makepkg compiler flags out of ring's C build and avoid tuning
    # release artifacts to the machine that happened to build them. Cargo's
    # release profile still optimizes for its target triple baseline.
    COMMAND "${CMAKE_COMMAND}" -E env --unset=CFLAGS --unset=CXXFLAGS --unset=LDFLAGS
        --unset=RUSTFLAGS --unset=CARGO_ENCODED_RUSTFLAGS
        "CARGO_TARGET_DIR=${KDROP_CARGO_TARGET_DIR}"
        "${CARGO_EXECUTABLE}" build --locked --release
        --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/backend/kdrop-backend/Cargo.toml"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${KDROP_HELPER_CARGO_OUTPUT}" "${KDROP_HELPER_OUTPUT}"
    DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/backend/kdrop-backend/Cargo.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/backend/kdrop-backend/Cargo.lock"
        ${KDROP_BACKEND_SOURCES}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/backend/kdrop-backend"
    VERBATIM
)
add_custom_target(kdrop-backend-helper ALL DEPENDS "${KDROP_HELPER_OUTPUT}")

qt_add_executable(kdrop
    src/main.cpp
    src/backend.cpp src/backend.h
    src/backend/owlycontroller.cpp src/backend/owlycontroller.h
    src/platform/autostart.cpp src/platform/autostart.h
    src/platform/receivedfileopener.cpp src/platform/receivedfileopener.h
    src/platform/systemtray.cpp src/platform/systemtray.h
    src/platform/notifications.cpp src/platform/notifications.h
    src/platform/singleinstance.cpp src/platform/singleinstance.h
)
qt_add_qml_module(kdrop
    URI com.github.EmkaczLabs.KDrop
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/pages/AirDropPage.qml
        qml/pages/TransfersPage.qml
        qml/pages/SettingsPage.qml
        qml/pages/DiagnosticsPage.qml
        qml/windows/SendWindow.qml
        qml/components/VisibilityControl.qml
        qml/components/DiscoveryRadar.qml
        qml/components/DeviceList.qml
        qml/components/FileDropArea.qml
        qml/components/StagedFiles.qml
        qml/components/IncomingOfferCard.qml
        qml/components/TransferCard.qml
    RESOURCE_PREFIX /qt/qml
)

target_link_libraries(kdrop PRIVATE
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Widgets
    KF6::Kirigami KF6::Notifications KF6::StatusNotifierItem
)
qt_add_resources(kdrop kdrop_translations
    PREFIX "/i18n"
    BASE "${KDROP_TRANSLATION_DIR}"
    FILES ${KDROP_TRANSLATION_QM_FILES}
)
add_dependencies(kdrop kdrop-backend-helper kdrop-translations)
target_compile_definitions(kdrop PRIVATE
    KDROP_BACKEND_INSTALL_PATH="${KDE_INSTALL_FULL_LIBEXECDIR}/kdrop-backend"
)

install(TARGETS kdrop ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(PROGRAMS "${KDROP_HELPER_OUTPUT}" DESTINATION "${KDE_INSTALL_LIBEXECDIR}")
install(FILES data/com.github.EmkaczLabs.KDrop.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES data/com.github.EmkaczLabs.KDrop.notifyrc DESTINATION "${KDE_INSTALL_DATADIR}/knotifications6")
install(FILES data/kdrop.svg data/kdrop-symbolic.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)
install(FILES data/desktop/kdrop-send.desktop
    DESTINATION "${KDE_INSTALL_DATADIR}/kio/servicemenus")

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.6 REQUIRED COMPONENTS DBus Test)
    qt_add_executable(backend-test tests/backend_test.cpp src/backend.cpp src/backend.h)
    target_link_libraries(backend-test PRIVATE Qt6::Core Qt6::Test)
    target_compile_definitions(backend-test PRIVATE
        KDROP_BACKEND_INSTALL_PATH="${KDE_INSTALL_FULL_LIBEXECDIR}/kdrop-backend"
    )
    add_test(NAME backend-test COMMAND backend-test)

    qt_add_executable(platform-ipc-test
        tests/platform/singleinstance_test.cpp
        src/platform/singleinstance.cpp src/platform/singleinstance.h
    )
    target_link_libraries(platform-ipc-test PRIVATE Qt6::Core Qt6::Network Qt6::Widgets Qt6::Test)
    add_test(NAME platform-ipc-test COMMAND platform-ipc-test)
    set_tests_properties(platform-ipc-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(notification-sanitizer-test
        tests/qa/notifications_sanitizer_test.cpp
        src/platform/notifications.cpp src/platform/notifications.h
    )
    target_link_libraries(notification-sanitizer-test PRIVATE Qt6::Core Qt6::Test KF6::Notifications)
    add_test(NAME notification-sanitizer-test COMMAND notification-sanitizer-test)

    find_program(KDROP_DBUS_RUN_SESSION_EXECUTABLE dbus-run-session REQUIRED)
    set(notification_test_data "${CMAKE_CURRENT_BINARY_DIR}/notification-test-data")
    configure_file(data/com.github.EmkaczLabs.KDrop.notifyrc
        "${notification_test_data}/knotifications6/com.github.EmkaczLabs.KDrop.notifyrc" COPYONLY)
    # Keep the application integration test beside its synthetic helper, away
    # from the real radio backend in the main build directory.
    set(desktop_test_bin "${CMAKE_CURRENT_BINARY_DIR}/desktop-test-bin")
    configure_file(tests/platform/desktop-helper-fixture.sh "${desktop_test_bin}/kdrop-backend" COPYONLY)
    qt_add_executable(notification-delivery-test
        tests/platform/notification_delivery_test.cpp
        src/backend/owlycontroller.cpp src/backend/owlycontroller.h
        src/platform/notifications.cpp src/platform/notifications.h
        src/platform/systemtray.cpp src/platform/systemtray.h src/platform/desktopintegration.h
    )
    set_target_properties(notification-delivery-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${desktop_test_bin}")
    target_link_libraries(notification-delivery-test PRIVATE Qt6::DBus Qt6::Widgets Qt6::Test KF6::Notifications KF6::StatusNotifierItem)
    add_test(NAME notification-delivery-test
        COMMAND "${KDROP_DBUS_RUN_SESSION_EXECUTABLE}" -- $<TARGET_FILE:notification-delivery-test>)
    set_tests_properties(notification-delivery-test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;XDG_DATA_HOME=${notification_test_data};XDG_CONFIG_HOME=${notification_test_data}/config")

    find_program(KDROP_QMLTEST_RUNNER qmltestrunner HINTS /usr/lib/qt6/bin REQUIRED)
    add_test(NAME qml-navigation-test
        COMMAND "${KDROP_QMLTEST_RUNNER}" -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/qml")
    set_tests_properties(qml-navigation-test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(autostart-test
        tests/platform/autostart_test.cpp
        src/platform/autostart.cpp src/platform/autostart.h
    )
    target_link_libraries(autostart-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME autostart-test COMMAND autostart-test)

    qt_add_executable(received-file-opener-test
        tests/platform/receivedfileopener_test.cpp
        src/platform/receivedfileopener.cpp src/platform/receivedfileopener.h
    )
    target_link_libraries(received-file-opener-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME received-file-opener-test COMMAND received-file-opener-test)

    qt_add_executable(owly-controller-test
        tests/backend/owlycontroller_test.cpp
        src/backend/owlycontroller.cpp src/backend/owlycontroller.h
    )
    target_link_libraries(owly-controller-test PRIVATE Qt6::Core Qt6::Test)
    target_compile_definitions(owly-controller-test PRIVATE
        KDROP_BACKEND_INSTALL_PATH="${KDE_INSTALL_FULL_LIBEXECDIR}/kdrop-backend"
    )
    add_test(NAME owly-controller-test COMMAND owly-controller-test)

    add_test(NAME rust-backend-test
        COMMAND "${CMAKE_COMMAND}" -E env --unset=CFLAGS --unset=CXXFLAGS --unset=LDFLAGS
            --unset=RUSTFLAGS --unset=CARGO_ENCODED_RUSTFLAGS
            "CARGO_TARGET_DIR=${KDROP_CARGO_TARGET_DIR}"
            "${CARGO_EXECUTABLE}" test --locked
            --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/backend/kdrop-backend/Cargo.toml"
    )

    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME i18n-catalog-test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/i18n/validate_po.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/po")

    add_test(NAME runtime-warnings-test
        COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tests/qa/check_runtime_warnings.sh" $<TARGET_FILE:kdrop>)
endif()
