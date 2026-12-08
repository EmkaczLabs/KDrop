pragma ComponentBehavior: Bound

import QtQuick
import QtCore as QtCore
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Dialogs as QQD
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: root

    title: qsTr("KDrop")
    width: 760
    height: 640
    minimumWidth: 420
    minimumHeight: 480
    visible: true
    pageStack.columnView.columnResizeMode: Kirigami.ColumnView.SingleColumn

    // The C++ shell injects this one context object for the QML presentation.
    // qmllint disable unqualified
    readonly property var service: backend
    readonly property var airDrop: controller
    // qmllint enable unqualified
    readonly property var report: service.diagnostics
    readonly property var radioCard: report.card || ({})
    readonly property bool hasDiagnostics: Object.keys(report).length > 0
    readonly property bool simulationMode: typeof airDrop.mockMode !== "undefined" && Boolean(airDrop.mockMode)
    property string selectedPeerId: ""
    property string selectedDestination: root.airDrop.destination
                                       || QtCore.StandardPaths.writableLocation(QtCore.StandardPaths.DownloadLocation) + "/AirDrop"
    // Filled only by an explicit desktop open-with/forward action. Paths wait
    // for the user to start AirDrop and choose a discovered peer.
    property var pendingFilePaths: []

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

    function transferStateText(state, simulated) {
        const isSimulated = simulated === undefined ? simulationMode : Boolean(simulated)
        let label
        switch (state) {
        case "waiting": label = qsTr("Waiting for your approval"); break
        case "accepted": label = qsTr("Receiving"); break
        case "sending": label = qsTr("Sending"); break
        case "transferring": label = qsTr("Transferring"); break
        case "completed": return isSimulated ? qsTr("Simulated completion; no physical transfer") : qsTr("Completed")
        case "declined": label = qsTr("Declined"); break
        case "withdrawn": label = qsTr("Sender withdrew the offer"); break
        case "declinedOrTimedOut": label = qsTr("Declined or expired"); break
        case "cancelled": label = qsTr("Cancelled"); break
        case "failed": label = qsTr("Failed"); break
        case "interrupted": label = qsTr("Interrupted when KDrop closed"); break
        default: label = qsTr("Status unavailable"); break
        }
        return isSimulated ? qsTr("Simulated: %1").arg(label) : label
    }

    function deviceDisplayName(name, fallback, simulated) {
        const displayName = name || fallback
        const isSimulated = simulated === undefined ? simulationMode : Boolean(simulated)
        return isSimulated ? qsTr("%1 (simulated)").arg(displayName) : displayName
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

    function stageDroppedFiles(urls) {
        const paths = urls.map(url => root.localPathFromUrl(url)).filter(path => path.length > 0)
        if (paths.length > 0)
            root.pendingFilePaths = root.pendingFilePaths.concat(paths)
    }

    function controllerValue(name, fallback) {
        const value = root.airDrop[name]
        return value === undefined || value === null ? fallback : value
    }

    function controllerHasMethod(name) {
        return typeof root.airDrop[name] === "function"
    }

    function controllerSet(name, value) {
        const setter = root.airDrop[name]
        if (typeof setter === "function") {
            if (arguments.length === 1)
                setter()
            else
                setter(value)
        }
    }

    function visibilityDurationLabel(seconds) {
        if (Number(seconds) === 0)
            return qsTr("Until disabled")
        if (Number(seconds) === 1800)
            return qsTr("30 minutes")
        return qsTr("10 minutes")
    }

    function openUniquePage(pageObjectName, pageComponent) {
        for (let index = 0; index < root.pageStack.depth; ++index) {
            const existingPage = root.pageStack.get(index)
            if (existingPage && existingPage.objectName === pageObjectName) {
                root.pageStack.currentIndex = index
                return existingPage
            }
        }
        return root.pageStack.push(pageComponent)
    }

    // Invoked by the system tray's Settings action through the QML root object.
    function openSettings() {
        return root.openUniquePage("kdrop-settings-page", settingsPageComponent)
    }

    function openHistory() {
        return root.openUniquePage("kdrop-history-page", historyPageComponent)
    }

    function openSessionDiagnostics() {
        return root.openUniquePage("kdrop-session-diagnostics-page", sessionDiagnosticsPageComponent)
    }

    function handleEscapeNavigation() {
        if (root.pageStack.depth <= 1 || root.pageStack.layers.depth > 1
                || clearHistoryDialog.visible || resetSettingsDialog.visible
                || fileDialog.visible || destinationDialog.visible)
            return false
        root.pageStack.goBack()
        return true
    }

    readonly property var activeTransferStates: ["waiting", "accepted", "sending", "transferring"]
    readonly property var activeTransfers: airDrop.transfers.filter(item => activeTransferStates.includes(item.state))

    function formatRemainingTime(seconds) {
        const minutes = Math.floor(seconds / 60)
        const remainingSeconds = seconds % 60
        if (minutes > 0)
            return qsTr("%1 min %2 sec").arg(minutes).arg(remainingSeconds, 2, 10, "0")
        return qsTr("%1 sec").arg(remainingSeconds)
    }

    function formatHistoryTimestamp(value) {
        const date = new Date(value)
        if (!Number.isFinite(date.getTime()))
            return qsTr("Date unavailable")
        return date.toLocaleString()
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

    pageStack.initialPage: Kirigami.ScrollablePage {
        id: page
        title: qsTr("AirDrop")
        padding: Kirigami.Units.largeSpacing

        ColumnLayout {
            width: page.availableWidth
            spacing: Kirigami.Units.largeSpacing

            ColumnLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Heading {
                    Layout.fillWidth: true
                    level: 1
                    text: qsTr("Send and receive with Apple devices")
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Kirigami.Theme.disabledTextColor
                        text: qsTr("KDrop is in early development. Check your wireless adapter before using AirDrop features.")
                    }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Kirigami.Theme.disabledTextColor
                    text: root.simulationMode
                          ? qsTr("Drop files here to stage them for a simulated send. Choose a demo device after discovery.")
                          : qsTr("Drop files here to stage them for sending. Choose a nearby device after discovery.")
                }
                    QQC2.Button {
                        text: qsTr("Settings")
                        icon.name: "settings-configure"
                        onClicked: root.openSettings()
                    }
                }
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: root.service.mock
                type: Kirigami.MessageType.Information
                text: qsTr("Mock mode is active. The diagnostic values are sample data; no wireless hardware was inspected or changed.")
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: root.simulationMode
                type: Kirigami.MessageType.Warning
                text: qsTr("Simulation mode: devices, offers, and transfer activity are simulated. No physical radio is used, no files are sent or received, and a simulated completion does not mean an AirDrop transfer finished.")
            }

            QQC2.Frame {
                Layout.fillWidth: true
                padding: Kirigami.Units.largeSpacing

                ColumnLayout {
                    anchors.fill: parent
                    spacing: Kirigami.Units.mediumSpacing

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.mediumSpacing

                        Kirigami.Icon {
                            source: "network-wireless"
                            Layout.preferredWidth: Kirigami.Units.iconSizes.large
                            Layout.preferredHeight: Kirigami.Units.iconSizes.large
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.smallSpacing
                            Kirigami.Heading {
                                Layout.fillWidth: true
                                level: 2
                                text: qsTr("Wireless diagnostics")
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                color: Kirigami.Theme.disabledTextColor
                                text: qsTr("This check only reads Owly's hardware report. It does not start or stop the radio.")
                            }
                        }
                        QQC2.Button {
                            text: root.service.busy ? qsTr("Checking…") : qsTr("Check")
                            icon.name: "view-refresh"
                            enabled: !root.service.busy
                            onClicked: root.service.requestDiagnostics()
                        }
                        QQC2.Button {
                            text: qsTr("Session diagnostics")
                            icon.name: "documentinfo"
                            onClicked: root.openSessionDiagnostics()
                        }
                    }

                    QQC2.ProgressBar {
                        Layout.fillWidth: true
                        indeterminate: true
                        visible: root.service.busy
                    }

                    Kirigami.InlineMessage {
                        Layout.fillWidth: true
                        visible: root.service.error.length > 0
                        type: Kirigami.MessageType.Error
                        text: root.service.error
                    }

                    QQC2.Label {
                        Layout.fillWidth: true
                        visible: !root.hasDiagnostics && !root.service.busy && root.service.error.length === 0
                        wrapMode: Text.Wrap
                        color: Kirigami.Theme.disabledTextColor
                        text: qsTr("No diagnostic report yet. Choose Check to read the current adapter and driver capabilities.")
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: root.width < 600 ? 1 : 2
                        rowSpacing: Kirigami.Units.mediumSpacing
                        columnSpacing: Kirigami.Units.largeSpacing
                        visible: root.hasDiagnostics

                        DiagnosticValue {
                            Layout.fillWidth: true
                            label: qsTr("Wireless adapter")
                            value: root.report.driver || qsTr("Not reported")
                        }
                        DiagnosticValue {
                            Layout.fillWidth: true
                            label: qsTr("Device identifier")
                            value: root.report.device || qsTr("Not reported")
                        }
                        DiagnosticValue {
                            Layout.fillWidth: true
                            label: qsTr("Radio mode")
                            value: root.report.mode || qsTr("Not reported")
                        }
                        DiagnosticValue {
                            Layout.fillWidth: true
                            label: qsTr("Driver profile")
                            value: root.report.status || qsTr("Not reported")
                        }
                        DiagnosticValue {
                            Layout.fillWidth: true
                            label: qsTr("Wireless interface")
                            value: root.report.station || qsTr("Not reported")
                        }
                        DiagnosticValue {
                            Layout.fillWidth: true
                            label: qsTr("AWDL channel")
                            value: root.report.channel !== undefined ? String(root.report.channel) : qsTr("Not reported")
                        }
                    }

                    Kirigami.InlineMessage {
                        Layout.fillWidth: true
                        visible: root.hasDiagnostics && root.report.hardware === false
                        type: Kirigami.MessageType.Error
                        text: qsTr("Owly did not identify supported wireless hardware. Review the notices below.")
                    }
                    Kirigami.InlineMessage {
                        Layout.fillWidth: true
                        visible: root.hasDiagnostics && root.report.mode === "exclusive"
                        type: Kirigami.MessageType.Warning
                        text: qsTr("Exclusive radio mode can disconnect normal Wi-Fi while an AirDrop session is active. KDrop has not started a session.")
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing
                        visible: root.hasDiagnostics && (root.report.issues || []).length > 0

                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 3
                            text: qsTr("Owly notices")
                        }
                        Repeater {
                            model: root.report.issues || []
                            delegate: RowLayout {
                                id: notice
                                required property string modelData
                                Layout.fillWidth: true
                                spacing: Kirigami.Units.smallSpacing
                                Kirigami.Icon {
                                    source: "dialog-warning"
                                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: notice.modelData
                                    wrapMode: Text.Wrap
                                }
                            }
                        }
                    }
                }
            }

            QQC2.Frame {
                Layout.fillWidth: true
                padding: Kirigami.Units.largeSpacing
                ColumnLayout {
                    anchors.fill: parent
                    spacing: Kirigami.Units.mediumSpacing
                    RowLayout {
                        Layout.fillWidth: true
                        Kirigami.Heading { Layout.fillWidth: true; level: 2; text: qsTr("AirDrop session") }
                        QQC2.Button {
                            text: root.airDrop.radioActive ? qsTr("Stop AirDrop")
                                  : root.airDrop.radioLeaseOwned ? qsTr("Retry radio cleanup")
                                  : root.airDrop.radioStarting ? qsTr("Starting…")
                                  : root.airDrop.backendReady ? qsTr("Start AirDrop")
                                  : qsTr("Connecting…")
                            icon.name: (root.airDrop.radioActive || root.airDrop.radioLeaseOwned) ? "media-playback-stop"
                                        : root.airDrop.radioStarting ? "view-refresh"
                                        : "media-playback-start"
                            enabled: root.airDrop.radioActive || root.airDrop.radioLeaseOwned || (root.airDrop.backendReady
                                      && !root.airDrop.radioStarting
                                      && !root.airDrop.confirmationRequired)
                            Accessible.name: root.airDrop.radioActive ? qsTr("Stop the AirDrop session")
                                               : root.airDrop.radioLeaseOwned ? qsTr("Retry radio lease cleanup")
                                               : root.airDrop.radioStarting ? qsTr("Starting the AirDrop radio")
                                               : !root.airDrop.backendReady ? qsTr("Connecting to the Owly backend")
                                               : qsTr("Start an AirDrop session")
                            onClicked: {
                                if (root.airDrop.radioActive || root.airDrop.radioLeaseOwned)
                                    root.airDrop.stopRadio()
                                else
                                    root.airDrop.startRadio(root.selectedDestination)
                            }
                        }
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        visible: !root.airDrop.radioActive
                        wrapMode: Text.Wrap
                        color: Kirigami.Theme.disabledTextColor
                        text: qsTr("Starting activates the adapter for AirDrop. KDrop will ask again before using exclusive or unknown radio mode.")
                    }
                    QQC2.ProgressBar {
                        Layout.fillWidth: true
                        visible: root.airDrop.radioStarting
                                 || (!root.airDrop.backendReady && root.airDrop.error.length === 0)
                        indeterminate: true
                    }
                    Kirigami.InlineMessage {
                        Layout.fillWidth: true
                        visible: root.airDrop.confirmationRequired
                        type: Kirigami.MessageType.Warning
                        text: qsTr("Owly reports %1 mode. Starting can disconnect normal Wi-Fi. Continue only if you accept that impact.").arg(root.airDrop.radioMode)
                        actions: [
                            Kirigami.Action {
                                text: qsTr("Start anyway")
                                icon.name: "dialog-ok-apply"
                                onTriggered: root.airDrop.confirmRadioStart()
                            },
                            Kirigami.Action {
                                text: qsTr("Cancel")
                                icon.name: "dialog-cancel"
                                onTriggered: root.airDrop.stopRadio()
                            }
                        ]
                    }
                    Kirigami.InlineMessage {
                        Layout.fillWidth: true
                        visible: root.airDrop.error.length > 0
                        type: Kirigami.MessageType.Error
                        text: root.airDrop.error
                    }
                    QQC2.Button {
                        visible: !root.airDrop.backendReady && root.airDrop.error.length > 0
                        text: qsTr("Retry backend connection")
                        icon.name: "view-refresh"
                        onClicked: root.airDrop.probe()
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: root.airDrop.radioActive
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 3
                            text: qsTr("Nearby devices")
                        }
                        QQC2.Button {
                                text: root.airDrop.discovering ? qsTr("Searching…") : qsTr("Find devices")
                            icon.name: "search"
                            enabled: !root.airDrop.discovering
                            onClicked: root.airDrop.discover(30)
                        }
                    }
                    QQC2.Frame {
                        Layout.fillWidth: true
                        padding: Kirigami.Units.mediumSpacing
                        ColumnLayout {
                            anchors.fill: parent
                            spacing: Kirigami.Units.smallSpacing
                            Kirigami.Heading {
                                Layout.fillWidth: true
                                level: 3
                                text: qsTr("Session settings")
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Default visibility duration: %1")
                                          .arg(root.visibilityDurationLabel(root.airDrop.visibilityDurationSeconds))
                                }
                                QQC2.Button {
                                    text: qsTr("Configure")
                                    icon.name: "settings-configure"
                                    onClicked: root.openSettings()
                                }
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: !root.airDrop.radioActive
                                wrapMode: Text.Wrap
                                color: Kirigami.Theme.disabledTextColor
                                text: qsTr("AirDrop is off. Choose Start AirDrop to become visible using this duration; changing settings will not start the radio.")
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: root.airDrop.radioActive && root.airDrop.visibilityDurationSeconds > 0
                                text: root.airDrop.visibilityRemainingSeconds === 0
                                      ? qsTr("Timed visibility is starting…")
                                      : qsTr("Visible for %1").arg(root.formatRemainingTime(root.airDrop.visibilityRemainingSeconds))
                                Accessible.name: root.airDrop.visibilityRemainingSeconds === 0
                                                ? qsTr("Timed AirDrop visibility is starting")
                                                : qsTr("AirDrop visibility ends in %1").arg(root.formatRemainingTime(root.airDrop.visibilityRemainingSeconds))
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: root.airDrop.radioActive && root.airDrop.visibilityDurationSeconds === 0
                                text: qsTr("Visible until you stop AirDrop.")
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: !root.airDrop.radioActive
                                text: qsTr("Current state: Off")
                                color: Kirigami.Theme.disabledTextColor
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: qsTr("Choose the receive folder")
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: root.selectedDestination
                                    wrapMode: Text.WrapAnywhere
                                    Accessible.name: qsTr("Receive folder: %1").arg(root.selectedDestination)
                                }
                                QQC2.Button {
                                    text: qsTr("Change…")
                                    icon.name: "folder-open"
                                    enabled: !root.airDrop.radioActive && !root.airDrop.radioStarting
                                             && !root.airDrop.confirmationRequired
                                    onClicked: destinationDialog.open()
                                }
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: root.airDrop.radioActive
                                wrapMode: Text.Wrap
                                color: Kirigami.Theme.disabledTextColor
                                text: qsTr("Stop AirDrop before changing the receive folder. This choice is saved for the next session.")
                            }
                        }
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        visible: root.airDrop.radioActive && root.airDrop.devices.length === 0
                        wrapMode: Text.Wrap
                        color: Kirigami.Theme.disabledTextColor
                        text: root.airDrop.discovering
                              ? (root.simulationMode ? qsTr("Looking for simulated devices…") : qsTr("Looking for nearby AirDrop devices…"))
                              : (root.simulationMode ? qsTr("No simulated devices yet. Choose Find devices to run a sample discovery.")
                                                     : qsTr("No nearby devices yet. Choose Find devices to search for 20 seconds."))
                    }
                    Repeater {
                        model: root.airDrop.devices
                        delegate: QQC2.Frame {
                            id: deviceDelegate
                            required property var modelData
                            Layout.fillWidth: true
                            RowLayout {
                                anchors.fill: parent
                                Kirigami.Icon { source: "computer"; Layout.preferredWidth: Kirigami.Units.iconSizes.medium; Layout.preferredHeight: Kirigami.Units.iconSizes.medium }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    QQC2.Label { Layout.fillWidth: true; text: root.deviceDisplayName(deviceDelegate.modelData.name, qsTr("Apple device")); font.bold: true; textFormat: Text.PlainText }
                                    QQC2.Label { Layout.fillWidth: true; text: deviceDelegate.modelData.model || ""; color: Kirigami.Theme.disabledTextColor; textFormat: Text.PlainText }
                                }
                                QQC2.Button {
                                    text: root.pendingFilePaths.length > 0 ? qsTr("Send selected files") : qsTr("Choose files")
                                    icon.name: "document-send"
                                    Accessible.name: root.pendingFilePaths.length > 0
                                                    ? qsTr("Send selected files to %1").arg(deviceDelegate.modelData.name || qsTr("Apple device"))
                                                    : qsTr("Choose files to send to %1").arg(deviceDelegate.modelData.name || qsTr("Apple device"))
                                    onClicked: {
                                        const peerId = String(deviceDelegate.modelData.peer_id)
                                        if (root.pendingFilePaths.length > 0) {
                                            root.airDrop.sendFiles(peerId, root.pendingFilePaths)
                                            root.pendingFilePaths = []
                                        } else {
                                            root.selectedPeerId = peerId
                                            fileDialog.open()
                                        }
                                    }
                                }
                            }
                        }
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        visible: root.airDrop.radioActive
                        wrapMode: Text.Wrap
                        color: Kirigami.Theme.disabledTextColor
                                text: root.simulationMode
                                      ? qsTr("Simulated incoming offers do not save files. Review each offer before accepting it. This build uses Everyone visibility; Contacts Only is not available.")
                                      : qsTr("Incoming files are saved in the selected folder. Review each offer before accepting it. This build uses Everyone visibility; Contacts Only is not available. The folder choice is saved for future sessions.")
                    }
                    Kirigami.InlineMessage {
                        Layout.fillWidth: true
                        visible: root.pendingFilePaths.length > 0
                        type: Kirigami.MessageType.Information
                        text: root.simulationMode
                              ? qsTr("%n file(s) were selected from another app. Start a simulated session, then choose a demo device below to preview a send. No file will be read or sent.", "", root.pendingFilePaths.length)
                              : qsTr("%n file(s) were selected from another app. Start an AirDrop session, then choose a nearby device below to send them. KDrop will not start the radio automatically.", "", root.pendingFilePaths.length)
                        actions: [
                            Kirigami.Action {
                                text: qsTr("Clear selection")
                                icon.name: "edit-clear"
                                onTriggered: root.pendingFilePaths = []
                            }
                        ]
                    }
                    Kirigami.Heading {
                        Layout.fillWidth: true
                        visible: root.activeTransfers.length > 0
                        level: 3
                        text: qsTr("Current transfers")
                    }
                    Repeater {
                        model: root.activeTransfers
                        delegate: QQC2.Frame {
                            id: transferDelegate
                            required property var modelData
                            Layout.fillWidth: true
                            Accessible.name: transferDelegate.modelData.direction === "incoming"
                                             ? qsTr("Incoming transfer from %1, %2").arg(root.deviceDisplayName(transferDelegate.modelData.sender, qsTr("unknown sender"))).arg(root.transferStateText(transferDelegate.modelData.state))
                                             : qsTr("Outgoing transfer to %1, %2").arg(root.deviceDisplayName(transferDelegate.modelData.peer_name, qsTr("device"))).arg(root.transferStateText(transferDelegate.modelData.state))
                            ColumnLayout {
                                anchors.fill: parent
                                RowLayout {
                                    Layout.fillWidth: true
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: Kirigami.Units.smallSpacing
                                        QQC2.Label {
                                            Layout.fillWidth: true
                                            text: transferDelegate.modelData.direction === "incoming"
                                                  ? (root.simulationMode ? qsTr("Simulated incoming offer from %1").arg(transferDelegate.modelData.sender || qsTr("unknown sender"))
                                                                         : qsTr("Incoming offer from %1").arg(transferDelegate.modelData.sender || qsTr("unknown sender")))
                                                  : (root.simulationMode
                                                     ? qsTr("Simulated send to %1").arg(root.deviceDisplayName(transferDelegate.modelData.peer_name, qsTr("device")))
                                                     : qsTr("Sending to %1").arg(root.deviceDisplayName(transferDelegate.modelData.peer_name, qsTr("device"))))
                                            font.bold: true
                                            textFormat: Text.PlainText
                                        }
                                        QQC2.Label {
                                            Layout.fillWidth: true
                                            text: root.transferStateText(transferDelegate.modelData.state)
                                            color: Kirigami.Theme.disabledTextColor
                                        }
                                    }
                                    QQC2.Button {
                                        visible: transferDelegate.modelData.state === "waiting"
                                        text: qsTr("Accept")
                                        icon.name: "dialog-ok-apply"
                                        Accessible.name: qsTr("Accept incoming transfer from %1").arg(transferDelegate.modelData.sender || qsTr("unknown sender"))
                                        onClicked: root.airDrop.acceptTransfer(String(transferDelegate.modelData.transfer_id))
                                    }
                                    QQC2.Button {
                                        visible: transferDelegate.modelData.state === "waiting"
                                        text: qsTr("Decline")
                                        icon.name: "dialog-cancel"
                                        Accessible.name: qsTr("Decline incoming transfer from %1").arg(transferDelegate.modelData.sender || qsTr("unknown sender"))
                                        onClicked: root.airDrop.declineTransfer(String(transferDelegate.modelData.transfer_id))
                                    }
                                    QQC2.Button {
                                        visible: transferDelegate.modelData.state === "sending" || transferDelegate.modelData.state === "transferring"
                                        text: qsTr("Cancel")
                                        icon.name: "process-stop"
                                        onClicked: root.airDrop.cancelTransfer(String(transferDelegate.modelData.transfer_id))
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: (transferDelegate.modelData.files || []).length > 0
                                    Repeater {
                                        model: transferDelegate.modelData.files || []
                                        delegate: QQC2.Label {
                                            required property string modelData
                                            required property int index
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                            textFormat: Text.PlainText
                                            text: {
                                                const sizes = transferDelegate.modelData.sizes || []
                                                const size = sizes[index]
                                                return size !== undefined && String(size).length > 0
                                                        ? qsTr("%1 — %2").arg(modelData).arg(root.formatFileSize(size))
                                                        : modelData
                                            }
                                        }
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: (transferDelegate.modelData.urls || []).length > 0
                                    QQC2.Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Link offer")
                                        font.bold: true
                                    }
                                    Repeater {
                                        model: transferDelegate.modelData.urls || []
                                        delegate: QQC2.Label {
                                            required property string modelData
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                            textFormat: Text.PlainText
                                            text: modelData
                                        }
                                    }
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    visible: transferDelegate.modelData.state === "waiting"
                                             && (transferDelegate.modelData.files || []).length === 0
                                             && (transferDelegate.modelData.urls || []).length === 0
                                    wrapMode: Text.Wrap
                                    color: Kirigami.Theme.disabledTextColor
                                    text: qsTr("Offer details are unavailable. Accept only if you recognize the sender.")
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    visible: transferDelegate.modelData.state === "waiting"
                                             && Number(transferDelegate.modelData.authorizationTimeoutSeconds || 0) > 0
                                    wrapMode: Text.Wrap
                                    color: Kirigami.Theme.disabledTextColor
                                    text: qsTr("Owly gives this request an authorization window of %1 seconds.").arg(transferDelegate.modelData.authorizationTimeoutSeconds)
                                }
                                QQC2.ProgressBar {
                                    Layout.fillWidth: true
                                    visible: transferDelegate.modelData.state === "accepted"
                                             || transferDelegate.modelData.state === "transferring"
                                             || (transferDelegate.modelData.state === "sending" && transferDelegate.modelData.progressAvailable)
                                    indeterminate: transferDelegate.modelData.direction === "incoming"
                                                   || !transferDelegate.modelData.progressAvailable
                                    from: 0
                                    to: Math.max(1, Number(transferDelegate.modelData.total || 1))
                                    value: Number(transferDelegate.modelData.sent || 0)
                                    Accessible.name: transferDelegate.modelData.direction === "incoming"
                                                     ? qsTr("Receiving file transfer; progress is unavailable from Owly")
                                                     : qsTr("Sending transfer; progress counts compressed archive bytes")
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    visible: transferDelegate.modelData.direction === "incoming"
                                             && (transferDelegate.modelData.state === "accepted"
                                                 || transferDelegate.modelData.state === "transferring")
                                    color: Kirigami.Theme.disabledTextColor
                                    text: root.simulationMode
                                          ? qsTr("This simulated indicator does not represent a real file transfer or receive progress.")
                                          : qsTr("Owly does not report receive progress. The indicator shows that the transfer is active, not how much is complete.")
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    visible: transferDelegate.modelData.progressAvailable && transferDelegate.modelData.direction === "outgoing"
                                    color: Kirigami.Theme.disabledTextColor
                                    text: root.simulationMode
                                          ? qsTr("Simulated progress: %1 of %2 compressed archive bytes.")
                                            .arg(root.formatFileSize(transferDelegate.modelData.sent))
                                            .arg(root.formatFileSize(transferDelegate.modelData.total))
                                          : qsTr("Sent %1 of %2 compressed archive bytes.")
                                            .arg(root.formatFileSize(transferDelegate.modelData.sent))
                                            .arg(root.formatFileSize(transferDelegate.modelData.total))
                                }
                            }
                        }
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        visible: root.airDrop.radioActive && root.activeTransfers.length === 0
                        wrapMode: Text.Wrap
                        color: Kirigami.Theme.disabledTextColor
                        text: qsTr("No active transfers.")
                    }
                }
            }

            QQC2.Frame {
                Layout.fillWidth: true
                padding: Kirigami.Units.mediumSpacing
                RowLayout {
                    anchors.fill: parent
                    ColumnLayout {
                        Layout.fillWidth: true
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 2
                            text: qsTr("Transfer history")
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: qsTr("%n saved record(s)", "", root.airDrop.history.length)
                            color: Kirigami.Theme.disabledTextColor
                        }
                    }
                    QQC2.Button {
                        text: qsTr("View history")
                        icon.name: "view-history"
                        onClicked: root.openHistory()
                    }
                }
            }

            QQC2.Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                font: Kirigami.Theme.smallFont
                color: Kirigami.Theme.disabledTextColor
                text: qsTr("KDrop is independent and is not affiliated with Apple or endorsed by KDE.")
            }
        }
    }

    DropArea {
        id: fileDropArea
        anchors.fill: parent
        z: 100
        onDropped: drop => {
            if (!drop.hasUrls)
                return
            root.stageDroppedFiles(drop.urls)
            drop.acceptProposedAction()
        }

        Rectangle {
            anchors.fill: parent
            visible: fileDropArea.containsDrag
            color: Kirigami.Theme.backgroundColor
            opacity: 0.94
            border.width: Kirigami.Units.largeSpacing
            border.color: Kirigami.Theme.highlightColor

            ColumnLayout {
                anchors.centerIn: parent
                Kirigami.Icon {
                    Layout.alignment: Qt.AlignHCenter
                    source: "document-import"
                    implicitWidth: Kirigami.Units.iconSizes.large
                    implicitHeight: Kirigami.Units.iconSizes.large
                }
                Kirigami.Heading {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Drop files to stage them for sending")
                }
                QQC2.Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("You will choose a device before any transfer starts.")
                }
            }
        }
    }

    Component {
        id: historyPageComponent

        Kirigami.ScrollablePage {
            id: historyPage
            objectName: "kdrop-history-page"
            title: qsTr("Transfer history")
            padding: Kirigami.Units.largeSpacing

            ColumnLayout {
                width: historyPage.availableWidth
                spacing: Kirigami.Units.largeSpacing

                RowLayout {
                    Layout.fillWidth: true
                    ColumnLayout {
                        Layout.fillWidth: true
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 1
                            text: qsTr("Transfer history")
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: qsTr("%n saved record(s)", "", root.airDrop.history.length)
                            color: Kirigami.Theme.disabledTextColor
                        }
                    }
                    QQC2.Button {
                        text: qsTr("Open receive folder")
                        icon.name: "folder-open"
                        Accessible.name: qsTr("Open the configured receive folder")
                        onClicked: root.airDrop.requestOpenReceiveFolder()
                    }
                    QQC2.Button {
                        text: qsTr("Clear history")
                        icon.name: "edit-clear-history"
                        enabled: root.airDrop.history.length > 0
                        onClicked: clearHistoryDialog.open()
                    }
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Kirigami.Theme.disabledTextColor
                    text: qsTr("Removing history records does not delete received or sent files.")
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    visible: root.airDrop.history.length === 0
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("No transfer history yet.")
                }

                Repeater {
                    model: root.airDrop.history
                    delegate: QQC2.Frame {
                        id: historyEntry
                        required property var modelData
                        Layout.fillWidth: true
                        Accessible.name: qsTr("%1 transfer with %2, %3")
                                         .arg(historyEntry.modelData.direction === "incoming" ? qsTr("Incoming") : qsTr("Outgoing"))
                                         .arg(root.deviceDisplayName(historyEntry.modelData.device, qsTr("unknown device"), historyEntry.modelData.simulated))
                                         .arg(root.transferStateText(historyEntry.modelData.status, historyEntry.modelData.simulated))

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: Kirigami.Units.smallSpacing

                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    QQC2.Label {
                                        Layout.fillWidth: true
                                        text: historyEntry.modelData.direction === "incoming"
                                              ? qsTr("From %1").arg(root.deviceDisplayName(historyEntry.modelData.device, qsTr("unknown device"), historyEntry.modelData.simulated))
                                              : qsTr("To %1").arg(root.deviceDisplayName(historyEntry.modelData.device, qsTr("unknown device"), historyEntry.modelData.simulated))
                                        font.bold: true
                                        textFormat: Text.PlainText
                                    }
                                    QQC2.Label {
                                        Layout.fillWidth: true
                                        text: qsTr("%1 · %2").arg(root.transferStateText(historyEntry.modelData.status, historyEntry.modelData.simulated))
                                             .arg(root.formatHistoryTimestamp(historyEntry.modelData.timestamp))
                                        color: Kirigami.Theme.disabledTextColor
                                    }
                                }
                                QQC2.Button {
                                    text: qsTr("Remove")
                                    icon.name: "edit-delete"
                                    Accessible.name: qsTr("Remove this history record; files will not be deleted")
                                    onClicked: root.airDrop.removeHistoryEntry(String(historyEntry.modelData.history_id))
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: (historyEntry.modelData.files || []).length > 0
                                Repeater {
                                    model: historyEntry.modelData.files || []
                                    delegate: RowLayout {
                                        id: historyFileRow
                                        required property string modelData
                                        required property int index
                                        Layout.fillWidth: true
                                        QQC2.Label {
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                            textFormat: Text.PlainText
                                            text: {
                                                const sizes = historyEntry.modelData.sizes || []
                                                const size = sizes[historyFileRow.index]
                                                return size !== undefined && String(size).length > 0
                                                        ? qsTr("%1 — %2").arg(historyFileRow.modelData).arg(root.formatFileSize(size))
                                                        : historyFileRow.modelData
                                            }
                                        }
                                        QQC2.Button {
                                            text: qsTr("Open")
                                            icon.name: "document-open"
                                            visible: historyEntry.modelData.direction === "incoming"
                                                     && !historyEntry.modelData.simulated
                                                     && historyEntry.modelData.status === "completed"
                                                     && (historyEntry.modelData.paths || []).length > historyFileRow.index
                                                     && String(historyEntry.modelData.paths[historyFileRow.index]).length > 0
                                            Accessible.name: qsTr("Open received file %1").arg(historyFileRow.modelData)
                                            onClicked: root.airDrop.requestOpenReceivedFile(
                                                           String(historyEntry.modelData.history_id), historyFileRow.index)
                                        }
                                    }
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    visible: Number(historyEntry.modelData.filesOmitted || 0) > 0
                                    wrapMode: Text.Wrap
                                    color: Kirigami.Theme.disabledTextColor
                                    text: qsTr("… and %n more file(s)", "", Number(historyEntry.modelData.filesOmitted || 0))
                                }
                            }

                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: String(historyEntry.modelData.error || "").length > 0
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                color: Kirigami.Theme.negativeTextColor
                                text: historyEntry.modelData.error || ""
                            }
                        }
                    }
                }

            }
        }
    }

    Component {
        id: settingsPageComponent

        Kirigami.ScrollablePage {
            id: settingsPage
            objectName: "kdrop-settings-page"
            title: qsTr("Settings")
            padding: Kirigami.Units.largeSpacing

            ColumnLayout {
                width: settingsPage.availableWidth
                spacing: Kirigami.Units.largeSpacing

                Kirigami.Heading {
                    Layout.fillWidth: true
                    level: 1
                    text: qsTr("Settings")
                }

                QQC2.Frame {
                    Layout.fillWidth: true
                    ColumnLayout {
                        anchors.fill: parent
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 2
                            text: qsTr("Visibility")
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("This sets the duration used when you explicitly start AirDrop. Settings never start the radio.")
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: qsTr("Default visibility duration")
                            }
                            QQC2.ComboBox {
                                textRole: "label"
                                valueRole: "seconds"
                                model: [
                                    { label: qsTr("10 minutes"), seconds: 600 },
                                    { label: qsTr("30 minutes"), seconds: 1800 },
                                    { label: qsTr("Until disabled"), seconds: 0 }
                                ]
                                currentValue: root.airDrop.visibilityDurationSeconds
                                Accessible.name: qsTr("Default AirDrop visibility duration")
                                onActivated: root.airDrop.setVisibilityDurationSeconds(Number(currentValue))
                            }
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: root.airDrop.radioActive && root.airDrop.visibilityDurationSeconds > 0
                            color: Kirigami.Theme.disabledTextColor
                            text: qsTr("Current session ends in %1").arg(root.formatRemainingTime(root.airDrop.visibilityRemainingSeconds))
                        }
                    }
                }

                QQC2.Frame {
                    Layout.fillWidth: true
                    ColumnLayout {
                        anchors.fill: parent
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 2
                            text: qsTr("Desktop integration")
                        }
                        QQC2.CheckBox {
                            Layout.fillWidth: true
                            text: qsTr("Show desktop notifications")
                            checked: Boolean(root.controllerValue("notificationsEnabled", false))
                            enabled: root.controllerHasMethod("setNotificationsEnabled")
                            onToggled: root.controllerSet("setNotificationsEnabled", checked)
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: !root.controllerHasMethod("setNotificationsEnabled")
                            wrapMode: Text.Wrap
                            color: Kirigami.Theme.disabledTextColor
                            text: qsTr("Notification preferences are not available in this build.")
                        }
                        QQC2.CheckBox {
                            Layout.fillWidth: true
                            text: qsTr("Keep KDrop running in the system tray when the window closes")
                            checked: Boolean(root.controllerValue("minimizeToTray", false))
                            enabled: root.controllerHasMethod("setMinimizeToTray")
                            onToggled: root.controllerSet("setMinimizeToTray", checked)
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: !root.controllerHasMethod("setMinimizeToTray")
                            wrapMode: Text.Wrap
                            color: Kirigami.Theme.disabledTextColor
                            text: qsTr("Close-to-tray preference is not available in this build.")
                        }
                        QQC2.CheckBox {
                            Layout.fillWidth: true
                            text: qsTr("Start KDrop automatically when I sign in")
                            checked: Boolean(root.controllerValue("autostartEnabled", false))
                            enabled: root.controllerHasMethod("setAutostartEnabled")
                            onToggled: root.controllerSet("setAutostartEnabled", checked)
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: Kirigami.Theme.disabledTextColor
                            text: qsTr("Autostart launches KDrop only. AirDrop stays off until you start it yourself.")
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: !root.controllerHasMethod("setAutostartEnabled")
                            wrapMode: Text.Wrap
                            color: Kirigami.Theme.disabledTextColor
                            text: qsTr("Autostart preference is not available in this build.")
                        }
                    }
                }

                QQC2.Frame {
                    Layout.fillWidth: true
                    ColumnLayout {
                        anchors.fill: parent
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 2
                            text: qsTr("Device identity")
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("A custom display name is only offered when the selected backend supports it.")
                        }
                        QQC2.TextField {
                            Layout.fillWidth: true
                            visible: Boolean(root.controllerValue("displayNameSupported", false))
                            enabled: root.controllerHasMethod("setDisplayName")
                            text: String(root.controllerValue("displayName", ""))
                            placeholderText: qsTr("Device display name")
                            Accessible.name: qsTr("AirDrop display name")
                            onEditingFinished: root.controllerSet("setDisplayName", text)
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: Boolean(root.controllerValue("displayNameSupported", false))
                            wrapMode: Text.Wrap
                            color: Kirigami.Theme.disabledTextColor
                            text: qsTr("Display name changes apply the next time AirDrop starts.")
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: !Boolean(root.controllerValue("displayNameSupported", false))
                            color: Kirigami.Theme.disabledTextColor
                            text: qsTr("Custom display name is not supported by this backend.")
                        }
                    }
                }

                QQC2.Frame {
                    Layout.fillWidth: true
                    ColumnLayout {
                        anchors.fill: parent
                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 2
                            text: qsTr("Transfer history")
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("Choose how many recent records to retain. Removing records never deletes files.")
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: qsTr("History records to keep")
                            }
                            QQC2.SpinBox {
                                from: 1
                                to: 100
                                value: Number(root.controllerValue("historyRetention", 100))
                                enabled: root.controllerHasMethod("setHistoryRetention")
                                Accessible.name: qsTr("Number of transfer history records to keep")
                                onValueModified: root.controllerSet("setHistoryRetention", value)
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Button {
                        text: qsTr("Restore defaults")
                        icon.name: "edit-reset"
                        enabled: root.controllerHasMethod("resetSettings")
                        onClicked: resetSettingsDialog.open()
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        visible: !root.controllerHasMethod("resetSettings")
                        wrapMode: Text.Wrap
                        color: Kirigami.Theme.disabledTextColor
                        text: qsTr("Restoring all settings is not available in this build.")
                    }
                }
            }
        }
    }

    Component {
        id: sessionDiagnosticsPageComponent

        Kirigami.ScrollablePage {
            id: sessionDiagnosticsPage
            objectName: "kdrop-session-diagnostics-page"
            readonly property alias diagnosticsDisplayText: diagnosticsOutput.text
            title: qsTr("Session diagnostics")
            padding: Kirigami.Units.largeSpacing

            ColumnLayout {
                width: sessionDiagnosticsPage.availableWidth
                spacing: Kirigami.Units.largeSpacing

                Kirigami.Heading {
                    Layout.fillWidth: true
                    level: 1
                    text: qsTr("Session diagnostics")
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Kirigami.Theme.disabledTextColor
                    text: qsTr("This is a read-only display of backend lifecycle diagnostics.")
                }

                QQC2.Label {
                    id: diagnosticsOutput
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font.family: "monospace"
                    text: String(root.controllerValue("sessionDiagnostics", ""))
                         || qsTr("No session diagnostics yet.")
                    Accessible.name: qsTr("Session diagnostics output")
                }
            }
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
            if (paths.length > 0 && root.selectedPeerId.length > 0)
                root.airDrop.sendFiles(root.selectedPeerId, paths)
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

    component DiagnosticValue: QQC2.Frame {
        id: valueRoot
        property string label
        property string value
        padding: Kirigami.Units.mediumSpacing
        background: Rectangle {
            radius: Kirigami.Units.smallSpacing
            color: Kirigami.Theme.backgroundColor
            border.color: Kirigami.Theme.disabledTextColor
        }
        ColumnLayout {
            anchors.fill: parent
            spacing: Kirigami.Units.smallSpacing
            QQC2.Label {
                Layout.fillWidth: true
                text: valueRoot.label
                color: Kirigami.Theme.disabledTextColor
                font: Kirigami.Theme.smallFont
            }
            QQC2.Label {
                Layout.fillWidth: true
                text: valueRoot.value
                wrapMode: Text.Wrap
                font.bold: true
                textFormat: Text.PlainText
            }
        }
    }

}
