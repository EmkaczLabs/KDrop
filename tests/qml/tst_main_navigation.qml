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
        property bool radioLeaseOwned: false
        property bool radioActive: false
        property bool radioStarting: false
        property bool confirmationRequired: false
        property bool mockMode: true
        property bool notificationsEnabled: true
        property bool minimizeToTray: true
        property bool autostartEnabled: false
        property string displayName: "KDrop Linux"
        property bool displayNameSupported: true
        property bool discovering: false
        property string radioMode: ""
        property string destination: "/tmp/KDrop-test"
        property int visibilityDurationSeconds: 600
        property int visibilityRemainingSeconds: 0
        property int historyRetention: 100
        property string error: ""
        property var devices: []
        property var transfers: []
        property var history: []
        property string sessionDiagnostics: "test diagnostics"
        property int startRadioCalls: 0
        property int stopRadioCalls: 0
        property int nextReqCounter: 0
        property var lastSent: null
        signal sendRequestStarted(string requestId, string transferId)
        signal sendRequestFailed(string requestId, string message)
        function probe() {}
        function setDestination(path) {}
        function setVisibilityDurationSeconds(seconds) {}
        function clearHistory() {}
        function removeHistoryEntry(id) {}
        function requestOpenReceivedFile(id, index) {}
        function requestRevealReceivedFile(id, index) {}
        function requestOpenReceiveFolder() {}
        function startRadio(path) { startRadioCalls += 1 }
        function confirmRadioStart() {}
        function stopRadio() { stopRadioCalls += 1 }
        function discover(seconds) {}
        function sendFiles(peer, files) {
            lastSent = { peer: peer, files: files }
            nextReqCounter += 1
            return "req-" + nextReqCounter
        }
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

    function test_fileStagingDeduplicatesAndRemovesIndividualFiles() {
        window.stageFiles(["/tmp/a.png", "/tmp/b.png", "/tmp/a.png"])
        compare(window.pendingFilePaths.length, 2)
        window.removeStagedFileAt(0)
        compare(window.pendingFilePaths.length, 1)
        compare(window.pendingFilePaths[0], "/tmp/b.png")
    }

    function test_sendWindowOpensWithoutAcquiringRadioAndPreservesExistingSession() {
        controller.startRadioCalls = 0
        controller.stopRadioCalls = 0
        controller.radioActive = true
        controller.backendReady = true
        window.pendingFilePaths = ["/tmp/sample.png"]
        const sendWin = window.openSendWindow()
        verify(sendWin !== null)
        verify(sendWin.visible)
        compare(sendWin.requestPhase, "selecting")
        compare(controller.startRadioCalls, 0)
        sendWin.close()
        compare(controller.stopRadioCalls, 0)
    }

    function test_sendWindowNewRequestIgnoresPreviousCompletedCancelledFailedAndUnrelatedTransfers() {
        controller.radioActive = true
        controller.backendReady = true
        controller.devices = [{ peer_id: "peer-1", name: "Phone A" }, { peer_id: "peer-2", name: "Phone B" }]
        controller.transfers = [
            { transfer_id: "old-done", direction: "outgoing", state: "completed", peer_name: "Phone A", files: ["old.jpg"] },
            { transfer_id: "old-cancel", direction: "outgoing", state: "cancelled", peer_name: "Phone A", files: ["cancel.jpg"] },
            { transfer_id: "old-fail", direction: "outgoing", state: "failed", peer_name: "Phone A", files: ["fail.jpg"], error: "Rejected" },
            { transfer_id: "unrelated-active", direction: "outgoing", state: "sending", peer_name: "Phone B", files: ["bg.pdf"] }
        ]

        window.pendingFilePaths = ["/tmp/new-photo.png"]
        const sendWin = window.openSendWindow()
        verify(sendWin.visible)
        compare(sendWin.requestPhase, "selecting")
        verify(!sendWin.isRequestCompleted)
        verify(!sendWin.isRequestSending)
        compare(sendWin.chosenPeerId, "")
        verify(!sendWin.canSend)

        // Select recipient and verify correlation with assigned backend transfer ID
        sendWin.chosenPeerId = "peer-1"
        sendWin.chosenPeerName = "Phone A"
        verify(sendWin.canSend)

        const reqId = controller.sendFiles("peer-1", sendWin.requestFiles)
        sendWin.backendRequestId = reqId
        sendWin.requestPhase = "sending"
        controller.transfers = controller.transfers.concat([
            { transfer_id: "tx-correlated", request_id: reqId, direction: "outgoing", state: "sending", peer_name: "Phone A", files: ["new-photo.png"] }
        ])
        controller.sendRequestStarted(reqId, "tx-correlated")
        compare(sendWin.boundTransferId, "tx-correlated")
        compare(sendWin.requestPhase, "sending")

        // Unrelated transfer completion must not complete this request
        controller.transfers = [
            { transfer_id: "unrelated-active", direction: "outgoing", state: "completed", peer_name: "Phone B", files: ["bg.pdf"] },
            { transfer_id: "tx-correlated", request_id: reqId, direction: "outgoing", state: "sending", peer_name: "Phone A", files: ["new-photo.png"] }
        ]
        compare(sendWin.requestPhase, "sending")

        // Queued second Dolphin request while sending must not hijack active request
        window.pendingFilePaths = ["/tmp/second.png"]
        window.openSendWindow()
        compare(window.queuedSendBatches.length, 1)
        compare(sendWin.requestFiles[0], "/tmp/new-photo.png")

        // Correlated transfer completes
        controller.transfers = [
            { transfer_id: "tx-correlated", request_id: reqId, direction: "outgoing", state: "completed", peer_name: "Phone A", files: ["new-photo.png"] }
        ]
        compare(sendWin.requestPhase, "completed")
        verify(sendWin.isRequestCompleted)

        // Next request starts fresh in recipient selection
        window.pendingFilePaths = ["/tmp/third.png"]
        window.openSendWindow()
        compare(sendWin.requestPhase, "selecting")
        compare(sendWin.chosenPeerId, "")
        compare(sendWin.boundTransferId, "")
        sendWin.close()
    }

    function test_sendWindowClearsMissingRecipientAndStopsOwnIdleSessionOnClose() {
        controller.stopRadioCalls = 0
        controller.radioActive = true
        controller.devices = [{ peer_id: "peer-1", name: "Phone A" }]
        controller.transfers = []
        window.pendingFilePaths = ["/tmp/a.png"]
        const sendWin = window.openSendWindow()
        sendWin.startedRadioForSend = true
        sendWin.chosenPeerId = "peer-1"

        controller.devices = []
        compare(sendWin.chosenPeerId, "")

        sendWin.close()
        compare(controller.stopRadioCalls, 1)
    }

    function test_repeatedNavigationAcrossAllFourDestinationsAndFormatting() {
        for (let i = 0; i < 3; ++i) {
            window.openTransfers()
            compare(window.pageStack.currentItem.objectName, "kdrop-history-page")
            window.openSettings()
            compare(window.pageStack.currentItem.objectName, "kdrop-settings-page")
            window.openSessionDiagnostics()
            compare(window.pageStack.currentItem.objectName, "kdrop-session-diagnostics-page")
        }
        compare(window.pageStack.depth, 4)
        compare(window.formatFileSize(0), "0 B")
        compare(window.formatFileSize(766976), "749 KB")
    }

    function test_sendWindowHandlesDeclinedOrTimedOut() {
        controller.radioActive = true
        controller.backendReady = true
        controller.devices = [{ peer_id: "peer-1", name: "Phone A" }]
        controller.transfers = []
        window.pendingFilePaths = ["/tmp/timeout.png"]
        const sendWin = window.openSendWindow()
        sendWin.chosenPeerId = "peer-1"
        sendWin.chosenPeerName = "Phone A"
        sendWin.backendRequestId = "req-timeout"
        sendWin.boundTransferId = "t-timeout"
        sendWin.requestPhase = "sending"

        controller.transfers = [{
            transfer_id: "t-timeout",
            request_id: "req-timeout",
            direction: "outgoing",
            state: "declinedOrTimedOut",
            stage: "",
            peer_name: "Phone A",
            files: ["timeout.png"]
        }]
        compare(sendWin.requestPhase, "cancelled")
        verify(sendWin.requestError.length > 0)
        sendWin.close()
    }
}
