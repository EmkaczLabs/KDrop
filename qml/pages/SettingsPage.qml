pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ScrollablePage {
    id: root

    required property var airDrop
    required property string selectedDestination
    required property var controllerHasMethod
    required property var controllerSet

    signal chooseDestinationRequested()
    signal openDiagnosticsRequested()
    signal clearHistoryRequested()
    signal resetSettingsRequested()

    objectName: "kdrop-settings-page"
    title: qsTr("Settings")
    padding: Kirigami.Units.largeSpacing

    readonly property bool radioLocked: Boolean(root.airDrop && (root.airDrop.radioActive || root.airDrop.radioStarting || root.airDrop.confirmationRequired))

    ColumnLayout {
        width: root.availableWidth
        spacing: Kirigami.Units.largeSpacing

        // General
        QQC2.Frame {
            Layout.fillWidth: true
            padding: Kirigami.Units.mediumSpacing

            Kirigami.FormLayout {
                anchors.fill: parent

                Kirigami.Heading {
                    Kirigami.FormData.isSection: true
                    text: qsTr("General")
                }

                RowLayout {
                    Kirigami.FormData.label: qsTr("Device name:")
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.TextField {
                        id: displayNameField
                        Layout.fillWidth: true
                        text: root.airDrop && root.airDrop.displayName ? String(root.airDrop.displayName) : ""
                        placeholderText: qsTr("KDrop Linux")
                        maximumLength: 63
                        enabled: root.controllerHasMethod("setDisplayName") && Boolean(root.airDrop && root.airDrop.displayNameSupported)
                        onEditingFinished: {
                            if (root.controllerHasMethod("setDisplayName"))
                                root.controllerSet("setDisplayName", text)
                        }
                    }

                    QQC2.Button {
                        text: qsTr("Apply")
                        enabled: displayNameField.enabled
                        onClicked: {
                            if (root.controllerHasMethod("setDisplayName"))
                                root.controllerSet("setDisplayName", displayNameField.text)
                        }
                    }
                }

                QQC2.ComboBox {
                    Kirigami.FormData.label: qsTr("Default visibility:")
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "seconds"
                    model: [
                        { label: qsTr("10 minutes"), seconds: 600 },
                        { label: qsTr("30 minutes"), seconds: 1800 },
                        { label: qsTr("Until disabled"), seconds: 0 }
                    ]
                    currentIndex: {
                        const sec = root.airDrop ? Number(root.airDrop.visibilityDurationSeconds) : 600
                        if (sec === 1800) return 1
                        if (sec === 0) return 2
                        return 0
                    }
                    onActivated: root.airDrop.setVisibilityDurationSeconds(Number(currentValue))
                }

                RowLayout {
                    Kirigami.FormData.label: qsTr("Receive folder:")
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.Label {
                        Layout.fillWidth: true
                        text: root.selectedDestination
                        elide: Text.ElideMiddle
                        textFormat: Text.PlainText
                    }

                    QQC2.Button {
                        text: qsTr("Change…")
                        icon.name: "folder-open"
                        enabled: !root.radioLocked
                        onClicked: root.chooseDestinationRequested()
                    }
                }

                QQC2.Label {
                    visible: root.radioLocked
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Kirigami.Theme.disabledTextColor
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    text: qsTr("Stop AirDrop before changing the receive folder.")
                }
            }
        }

        // Desktop integration
        QQC2.Frame {
            Layout.fillWidth: true
            padding: Kirigami.Units.mediumSpacing

            ColumnLayout {
                anchors.fill: parent
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Heading {
                    level: 3
                    text: qsTr("Desktop integration")
                }

                QQC2.CheckBox {
                    Layout.fillWidth: true
                    text: qsTr("Show desktop notifications for incoming offers and transfers")
                    checked: Boolean(root.airDrop && root.airDrop.notificationsEnabled)
                    enabled: root.controllerHasMethod("setNotificationsEnabled")
                    onToggled: root.controllerSet("setNotificationsEnabled", checked)
                }

                QQC2.CheckBox {
                    Layout.fillWidth: true
                    text: qsTr("Keep KDrop running in the system tray when the window closes")
                    checked: Boolean(root.airDrop && root.airDrop.minimizeToTray)
                    enabled: root.controllerHasMethod("setMinimizeToTray")
                    onToggled: root.controllerSet("setMinimizeToTray", checked)
                }

                QQC2.CheckBox {
                    Layout.fillWidth: true
                    text: qsTr("Start KDrop automatically when I sign in (AirDrop stays off)")
                    checked: Boolean(root.airDrop && root.airDrop.autostartEnabled)
                    enabled: root.controllerHasMethod("setAutostartEnabled")
                    onToggled: root.controllerSet("setAutostartEnabled", checked)
                }
            }
        }

        // Privacy and storage
        QQC2.Frame {
            Layout.fillWidth: true
            padding: Kirigami.Units.mediumSpacing

            ColumnLayout {
                anchors.fill: parent
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Heading {
                    level: 3
                    text: qsTr("Privacy and storage")
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.Label {
                        Layout.fillWidth: true
                        text: qsTr("History records to retain:")
                    }

                    QQC2.SpinBox {
                        from: 1
                        to: 100
                        value: root.airDrop ? Number(root.airDrop.historyRetention || 100) : 100
                        enabled: root.controllerHasMethod("setHistoryRetention")
                        onValueModified: root.controllerSet("setHistoryRetention", value)
                    }

                    QQC2.Button {
                        text: qsTr("Clear history")
                        icon.name: "edit-clear-history"
                        enabled: Boolean(root.airDrop && root.airDrop.history && root.airDrop.history.length > 0)
                        onClicked: root.clearHistoryRequested()
                    }
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Kirigami.Theme.disabledTextColor
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    text: qsTr("Incoming transfers always require explicit approval. Received files are never opened automatically.")
                }
            }
        }

        // Advanced
        QQC2.Frame {
            Layout.fillWidth: true
            padding: Kirigami.Units.mediumSpacing

            RowLayout {
                anchors.fill: parent
                spacing: Kirigami.Units.smallSpacing

                QQC2.Button {
                    text: qsTr("Hardware diagnostics")
                    icon.name: "network-wired"
                    onClicked: root.openDiagnosticsRequested()
                }

                Item { Layout.fillWidth: true }

                QQC2.Button {
                    text: qsTr("Restore defaults")
                    icon.name: "edit-undo"
                    enabled: root.controllerHasMethod("resetSettings")
                    onClicked: root.resetSettingsRequested()
                }
            }
        }
    }
}
