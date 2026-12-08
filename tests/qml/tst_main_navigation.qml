import QtQuick
import QtTest

TestCase {
    id: testCase
    name: "MainNavigation"

    property var window: null
    property QtObject backend: QtObject {
        property bool mock: true
        property var diagnostics: ({})
        property bool busy: false
        property string error: ""
        function requestDiagnostics() {}
    }
    property QtObject controller: QtObject {
        property bool backendReady: false
        property bool radioActive: false
        property bool radioStarting: false
        property bool confirmationRequired: false
        property bool mockMode: true
        property bool discovering: false
        property string radioMode: ""
        property string destination: "/tmp/KDrop-test"
        property int visibilityDurationSeconds: 600
        property int visibilityRemainingSeconds: 0
        property string error: ""
        property var devices: []
        property var transfers: []
        property var history: []
        property string sessionDiagnostics: "test diagnostics"
        function probe() {}
        function setDestination(path) {}
        function setVisibilityDurationSeconds(seconds) {}
        function clearHistory() {}
        function removeHistoryEntry(id) {}
        function requestOpenReceivedFile(id, index) {}
        function requestOpenReceiveFolder() {}
        function startRadio(path) {}
        function confirmRadioStart() {}
        function stopRadio() {}
        function discover(seconds) {}
        function sendFiles(peer, files) {}
        function acceptTransfer(id) {}
        function declineTransfer(id) {}
        function cancelTransfer(id) {}
        function setNotificationsEnabled(enabled) {}
        function setMinimizeToTray(enabled) {}
        function setAutostartEnabled(enabled) {}
        function setDisplayName(name) {}
        function setHistoryRetention(count) {}
        function resetSettings() {}
    }

    function init() {
        const component = Qt.createComponent(Qt.resolvedUrl("../../qml/Main.qml"))
        verify(component.status === Component.Ready, component.errorString())
        window = component.createObject(null)
        verify(window !== null, "Main QML window should instantiate with mock contexts")
        tryCompare(window.pageStack, "depth", 1)
    }

    function cleanup() {
        if (window) {
            window.close()
            window.destroy()
            window = null
        }
    }

    function test_settingsNavigationIsUniqueAndBackable() {
        window.openSettings()
        tryCompare(window.pageStack, "depth", 2)
        compare(window.pageStack.currentItem.objectName, "kdrop-settings-page")

        window.openHistory()
        tryCompare(window.pageStack, "depth", 3)
        compare(window.pageStack.currentItem.objectName, "kdrop-history-page")

        window.openSettings()
        compare(window.pageStack.depth, 3, "programmatic settings navigation reuses the existing page")
        compare(window.pageStack.currentIndex, 1)
        compare(window.pageStack.currentItem.objectName, "kdrop-settings-page")

        verify(window.handleEscapeNavigation(), "Escape navigation should return to the preceding page")
        compare(window.pageStack.currentIndex, 0)
        compare(window.pageStack.currentItem.title, "AirDrop")

        window.openSettings()
        compare(window.pageStack.depth, 3, "reopening settings must not add another settings page")
        compare(window.pageStack.currentIndex, 1)
    }

    function test_escapeNavigationReturnsFromSettings() {
        window.openSettings()
        tryCompare(window.pageStack, "depth", 2)
        verify(window.handleEscapeNavigation())
        tryCompare(window.pageStack, "currentIndex", 0)
        compare(window.pageStack.currentItem.title, "AirDrop")
    }

    function test_escapeShortcutIsEnabledWithBackTarget() {
        window.openSettings()
        const shortcut = findChild(window, "kdrop-back-shortcut")
        verify(shortcut !== null)
        verify(shortcut.enabled)
    }

    function test_sessionDiagnosticsDisplaysTextWithoutParsing() {
        window.openSessionDiagnostics()
        tryCompare(window.pageStack, "depth", 2)
        compare(window.pageStack.currentItem.objectName, "kdrop-session-diagnostics-page")
        compare(window.pageStack.currentItem.diagnosticsDisplayText, "test diagnostics")
    }

    function test_localPathFromUrlDecodesFileUrls() {
        compare(window.localPathFromUrl("file:///home/emkacz/My%20Photo.png"), "/home/emkacz/My Photo.png")
        compare(window.localPathFromUrl("file://localhost/tmp/test.txt"), "/tmp/test.txt")
        compare(window.localPathFromUrl("https://example.com/file.txt"), "")
    }
}
