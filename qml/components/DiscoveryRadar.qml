pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Item {
    id: root

    property var devices: []
    property bool active: false
    property bool searching: false
    property string selectedPeerId: ""
    property bool animate: true
    signal deviceActivated(string peerId)

    implicitHeight: Kirigami.Units.gridUnit * 11
    Layout.fillWidth: true

    readonly property bool shouldAnimate: root.visible && root.animate && (root.searching || root.active)

    // Decorative pulse phase for the outer ring when searching.
    property real pulsePhase: 0.0
    NumberAnimation on pulsePhase {
        running: root.visible && root.animate && root.searching
        from: 0.0
        to: 1.0
        duration: 2200
        loops: Animation.Infinite
    }

    onPulsePhaseChanged: radarCanvas.requestPaint()
    onActiveChanged: radarCanvas.requestPaint()
    onSearchingChanged: radarCanvas.requestPaint()
    onDevicesChanged: radarCanvas.requestPaint()

    Canvas {
        id: radarCanvas
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            const cx = width / 2
            const cy = height / 2
            const maxRadius = Math.max(24, Math.min(width, height) / 2 - 12)
            const baseColor = Kirigami.Theme.textColor
            const accentColor = Kirigami.Theme.highlightColor

            for (let i = 1; i <= 3; ++i) {
                const r = (maxRadius * i) / 3
                ctx.beginPath()
                ctx.arc(cx, cy, r, 0, Math.PI * 2)
                ctx.strokeStyle = Qt.rgba(baseColor.r, baseColor.g, baseColor.b, root.active ? 0.14 : 0.07)
                ctx.lineWidth = 1.2
                ctx.stroke()
            }

            if (root.searching && root.pulsePhase > 0) {
                const pr = maxRadius * root.pulsePhase
                const alpha = (1.0 - root.pulsePhase) * 0.45
                ctx.beginPath()
                ctx.arc(cx, cy, pr, 0, Math.PI * 2)
                ctx.strokeStyle = Qt.rgba(accentColor.r, accentColor.g, accentColor.b, alpha)
                ctx.lineWidth = 2.0
                ctx.stroke()
            }
        }
    }

    // Central computer representation
    Rectangle {
        id: centerBadge
        width: Kirigami.Units.gridUnit * 3
        height: width
        radius: width / 2
        anchors.centerIn: parent
        color: root.active
               ? Qt.rgba(Kirigami.Theme.highlightColor.r, Kirigami.Theme.highlightColor.g, Kirigami.Theme.highlightColor.b, 0.16)
               : Kirigami.Theme.alternateBackgroundColor
        border.width: 1.5
        border.color: root.active ? Kirigami.Theme.highlightColor : Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.2)

        Kirigami.Icon {
            anchors.centerIn: parent
            source: "kdrop"
            width: Kirigami.Units.iconSizes.medium
            height: Kirigami.Units.iconSizes.medium
        }
    }

    // Decorative device nodes positioned evenly on the middle ring.
    // Never implies physical direction or distance.
    Repeater {
        model: root.devices.slice(0, 6)
        delegate: QQC2.AbstractButton {
            id: nodeButton
            required property int index
            required property var modelData

            readonly property int count: Math.min(6, root.devices.length)
            readonly property real angle: -Math.PI / 2 + (index * 2 * Math.PI) / Math.max(1, count)
            readonly property real ringRadius: Math.max(48, Math.min(root.width, root.height) * 0.34)
            readonly property string peerId: String(modelData.peer_id || "")
            readonly property bool selected: root.selectedPeerId === peerId

            width: Kirigami.Units.gridUnit * 4.5
            height: Kirigami.Units.gridUnit * 3.4
            x: (root.width / 2) + Math.cos(angle) * ringRadius - width / 2
            y: (root.height / 2) + Math.sin(angle) * ringRadius - height / 2
            Accessible.name: String(modelData.name || qsTr("Apple device"))
            onClicked: root.deviceActivated(peerId)

            ColumnLayout {
                anchors.fill: parent
                spacing: 2

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 2.1
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 2.1
                    radius: Kirigami.Units.gridUnit * 1.05
                    color: nodeButton.selected
                           ? Kirigami.Theme.highlightColor
                           : Kirigami.Theme.backgroundColor
                    border.width: nodeButton.selected ? 2 : 1
                    border.color: nodeButton.selected
                                  ? Kirigami.Theme.highlightColor
                                  : Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.25)

                    Kirigami.Icon {
                        anchors.centerIn: parent
                        source: "smartphone"
                        width: Kirigami.Units.iconSizes.smallMedium
                        height: Kirigami.Units.iconSizes.smallMedium
                    }
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    text: String(nodeButton.modelData.name || qsTr("Apple device"))
                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                    font.bold: nodeButton.selected
                }
            }
        }
    }
}
