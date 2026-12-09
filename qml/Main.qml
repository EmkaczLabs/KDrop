pragma ComponentBehavior: Bound

import QtQuick
import QtCore as QtCore
import QtQuick.Controls as QQC2
import QtQuick.Dialogs as QQD
import org.kde.kirigami as Kirigami
import "pages"
import "windows"

Kirigami.ApplicationWindow {
    id: root

    title: qsTr("KDrop")
    width: 600
    height: 680
    minimumWidth: 420
    minimumHeight: 480
    visible: true
    pageStack.columnView.columnResizeMode: Kirigami.ColumnView.SingleColumn

    // The C++ shell injects these context objects for the QML presentation.
    // qmllint disable unqualified
    readonly property var service: backend
    readonly property var airDrop: controller
    // qmllint enable unqualified
    readonly property bool simulationMode: typeof airDrop.mockMode !== "undefined" && Boolean(airDrop.mockMode)

    property string selectedPeerId: ""
    property string selectedDestination: root.airDrop.destination
                                       || QtCore.StandardPaths.writableLocation(QtCore.StandardPaths.DownloadLocation) + "/AirDrop"
    property var pendingFilePaths: []
    property var queuedSendBatches: []

    readonly property var activeTransferStates: ["waiting", "accepted", "sending", "transferring"]
    readonly property var activeTransfers: (airDrop.transfers || []).filter(item => activeTransferStates.includes(item.state))

    function formatFileSize(value) {
        const bytes = Number(value)
        if (!Number.isFinite(bytes) || bytes < 0)
            return qsTr("Size unavailable")
        const units = ["B", "KB", "MB", "GB", "TB"]
        let size = bytes
        let unit = 0
        while (size >= 1024 && unit < units.length - 1) {
            size /= 1024
            ++unit
        }
        const digits = unit === 0 || size >= 10 ? 0 : 1
        return qsTr("%1 %2").arg(size.toFixed(digits)).arg(units[unit])
    }

    function localPathFromUrl(url) {
        const value = url.toString()
        if (!value.startsWith("file://"))
            return ""
        let path = value.substring(7)
        if (path.startsWith("localhost/"))
            path = path.substring(9)
        if (!path.startsWith("/"))
            return ""
        try {
            return decodeURIComponent(path)
        } catch (error) {
            return ""
        }
    }

    function formatHistoryTimestamp(value) {
        const date = new Date(value)
        if (!Number.isFinite(date.getTime()))
            return qsTr("Date unavailable")
        const now = new Date()
        const startOfToday = new Date(now.getFullYear(), now.getMonth(), now.getDate())
        const startOfDate = new Date(date.getFullYear(), date.getMonth(), date.getDate())
        const diffDays = Math.round((startOfToday.getTime() - startOfDate.getTime()) / 86400000)
        const timeText = Qt.formatTime(date, "HH:mm")
        if (diffDays === 0)
            return qsTr("Today, %1").arg(timeText)
        if (diffDays === 1)
            return qsTr("Yesterday, %1").arg(timeText)
        if (date.getFullYear() === now.getFullYear())
            return Qt.formatDateTime(date, "d MMM, HH:mm")
        return Qt.formatDateTime(date, "dd.MM.yyyy, HH:mm")
    }

    function controllerHasMethod(name) {
        return typeof root.airDrop[name] === "function"
    }

    function controllerSet(name, value) {
        if (!root.controllerHasMethod(name))
            return false
        if (arguments.length > 1)
            root.airDrop[name](value)
        else
            root.airDrop[name]()
        return true
    }

    function stageFiles(paths) {
        const merged = root.pendingFilePaths.slice()
        for (let i = 0; i < paths.length; ++i) {
            const p = String(paths[i] || "")
            if (p.length > 0 && !merged.includes(p))
                merged.push(p)
        }
        root.pendingFilePaths = merged
    }

    function removeStagedFileAt(index) {
        if (index < 0 || index >= root.pendingFilePaths.length)
            return
        const copy = root.pendingFilePaths.slice()
        copy.splice(index, 1)
        root.pendingFilePaths = copy
    }

    function openUniquePage(pageObjectName, pageComponent) {
        for (let index = 0; index < root.pageStack.depth; ++index) {
            const existingPage = root.pageStack.get(index)
            if (existingPage && existingPage.objectName === pageObjectName) {
                root.pageStack.currentIndex = index
                return existingPage
            }
        }
        // Parent to root.contentItem so QQuickItem is in the scene before componentComplete,
        // without pre-inserting it into columnView before pageStack.push().
        const pageObj = pageComponent.createObject(root.contentItem)
        return root.pageStack.push(pageObj)
    }

    // Invoked by C++ tray / actions through the QML root object.
    function openSettings() {
        return root.openUniquePage("kdrop-settings-page", settingsPageComponent)
    }

    function openHistory() {
        return root.openUniquePage("kdrop-history-page", transfersPageComponent)
    }

    function openTransfers() {
        return root.openHistory()
    }

    function openSessionDiagnostics() {
        return root.openUniquePage("kdrop-session-diagnostics-page", diagnosticsPageComponent)
    }

    function openSendWindow() {
        const files = root.pendingFilePaths.slice()
        if (sendWindow.visible && sendWindow.isRequestSending) {
            if (files.length > 0) {
                const q = root.queuedSendBatches.slice()
                q.push(files)
                root.queuedSendBatches = q
            }
            sendWindow.raise()
            sendWindow.requestActivate()
            return sendWindow
        }
        if (sendWindow.visible && sendWindow.requestPhase === "selecting") {
            sendWindow.appendFiles(files)
            sendWindow.raise()
            sendWindow.requestActivate()
            return sendWindow
        }
        sendWindow.openForFiles(files)
        return sendWindow
    }

    function handleEscapeNavigation() {
        if (root.pageStack.depth <= 1 || root.pageStack.layers.depth > 1
                || clearHistoryDialog.visible || resetSettingsDialog.visible
                || fileDialog.visible || destinationDialog.visible)
            return false
        root.pageStack.goBack()
        return true
    }

    Component.onCompleted: {
        if (!root.service.mock && !root.simulationMode)
            root.airDrop.probe()
    }

    Connections {
        target: root.airDrop
        function onDestinationChanged() {
            if (root.airDrop.destination.length > 0)
                root.selectedDestination = root.airDrop.destination
        }
    }

    pageStack.initialPage: AirDropPage {
        airDrop: root.airDrop
        service: root.service
        selectedDestination: root.selectedDestination
        simulationMode: root.simulationMode
        pendingFilePaths: root.pendingFilePaths
        selectedPeerId: root.selectedPeerId
        activeTransfers: root.activeTransfers
        sizeFormatter: root.formatFileSize
        timestampFormatter: root.formatHistoryTimestamp
        urlDecoder: root.localPathFromUrl

        onOpenTransfersRequested: root.openTransfers()
        onOpenSettingsRequested: root.openSettings()
        onOpenDiagnosticsRequested: root.openSessionDiagnostics()
        onChooseFilesForPeer: peerId => {
            root.selectedPeerId = peerId
            fileDialog.open()
        }
        onChooseFilesRequested: {
            root.selectedPeerId = ""
            fileDialog.open()
        }
        onFilesDropped: paths => root.stageFiles(paths)
        onRemoveStagedFile: index => root.removeStagedFileAt(index)
        onClearStagedFiles: root.pendingFilePaths = []
        onSendStagedToPeer: peerId => {
            if (root.pendingFilePaths.length > 0) {
                root.airDrop.sendFiles(peerId, root.pendingFilePaths)
                root.pendingFilePaths = []
            }
        }
    }

    Component {
        id: transfersPageComponent
        TransfersPage {
            airDrop: root.airDrop
            simulationMode: root.simulationMode
            activeTransfers: root.activeTransfers
            sizeFormatter: root.formatFileSize
            timestampFormatter: root.formatHistoryTimestamp
            onClearHistoryRequested: clearHistoryDialog.open()
        }
    }

    Component {
        id: settingsPageComponent
        SettingsPage {
            airDrop: root.airDrop
            selectedDestination: root.selectedDestination
            controllerHasMethod: root.controllerHasMethod
            controllerSet: root.controllerSet
            onChooseDestinationRequested: destinationDialog.open()
            onOpenDiagnosticsRequested: root.openSessionDiagnostics()
            onClearHistoryRequested: clearHistoryDialog.open()
            onResetSettingsRequested: resetSettingsDialog.open()
        }
    }

    Component {
        id: diagnosticsPageComponent
        DiagnosticsPage {
            service: root.service
            airDrop: root.airDrop
        }
    }

    SendWindow {
        id: sendWindow
        airDrop: root.airDrop
        selectedDestination: root.selectedDestination
        simulationMode: root.simulationMode
        pendingFilePaths: root.pendingFilePaths
        queuedCount: root.queuedSendBatches.length
        sizeFormatter: root.formatFileSize
        timestampFormatter: root.formatHistoryTimestamp
        onSendTriggered: (peerId, files) => {
            root.pendingFilePaths = []
        }
        onClearPendingFiles: root.pendingFilePaths = []
        onNextQueuedRequested: {
            if (root.queuedSendBatches.length === 0)
                return
            const q = root.queuedSendBatches.slice()
            const nextFiles = q.shift()
            root.queuedSendBatches = q
            root.pendingFilePaths = nextFiles
            sendWindow.openForFiles(nextFiles)
        }
    }

    Shortcut {
        objectName: "kdrop-back-shortcut"
        sequence: "Escape"
        context: Qt.WindowShortcut
        enabled: root.pageStack.depth > 1 && root.pageStack.layers.depth === 1
                 && !clearHistoryDialog.visible && !resetSettingsDialog.visible
                 && !fileDialog.visible && !destinationDialog.visible
        onActivated: root.handleEscapeNavigation()
    }

    QQC2.Dialog {
        id: resetSettingsDialog
        title: qsTr("Restore default settings?")
        modal: true
        standardButtons: QQC2.Dialog.Yes | QQC2.Dialog.Cancel
        onAccepted: root.controllerSet("resetSettings")

        QQC2.Label {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("This restores KDrop preferences and preserves transfer history. It does not start or stop AirDrop.")
        }
    }

    QQC2.Dialog {
        id: clearHistoryDialog
        title: qsTr("Clear transfer history?")
        modal: true
        standardButtons: QQC2.Dialog.Yes | QQC2.Dialog.Cancel
        onAccepted: root.airDrop.clearHistory()

        QQC2.Label {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("This permanently removes the history records. Files on disk will not be changed.")
        }
    }

    QQD.FileDialog {
        id: fileDialog
        title: qsTr("Choose files to send")
        fileMode: QQD.FileDialog.OpenFiles
        onAccepted: {
            const paths = selectedFiles
                .map(url => root.localPathFromUrl(url))
                .filter(path => path.length > 0)
            if (paths.length === 0)
                return
            if (root.selectedPeerId.length > 0) {
                root.airDrop.sendFiles(root.selectedPeerId, paths)
                root.selectedPeerId = ""
            } else {
                root.stageFiles(paths)
            }
        }
    }

    QQD.FolderDialog {
        id: destinationDialog
        title: qsTr("Choose the receive folder")
        onAccepted: {
            const path = root.localPathFromUrl(selectedFolder)
            if (path.length > 0) {
                root.selectedDestination = path
                root.airDrop.setDestination(path)
            }
        }
    }
}
