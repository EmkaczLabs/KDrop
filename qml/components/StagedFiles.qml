pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.Frame {
    id: root

    property var filePaths: []
    property var airDrop: null
    property var sizeFormatter: null
    property bool compact: false
    property bool editable: true
    signal removeRequested(int index)
    signal clearRequested()
    signal addRequested()

    visible: filePaths.length > 0
    padding: Kirigami.Units.mediumSpacing

    function baseName(path) {
        const text = String(path || "")
        const idx = text.lastIndexOf("/")
        return idx >= 0 ? text.substring(idx + 1) : text
    }

    function totalSizeLabel() {
        if (!root.airDrop || typeof root.airDrop.localFileSize !== "function" || !root.sizeFormatter)
            return ""
        let total = 0
        let known = 0
        for (let i = 0; i < root.filePaths.length; ++i) {
            const sz = Number(root.airDrop.localFileSize(String(root.filePaths[i])))
            if (Number.isFinite(sz) && sz >= 0) {
                total += sz
                ++known
            }
        }
        return known > 0 ? root.sizeFormatter(total) : ""
    }

    readonly property string totalSizeText: totalSizeLabel()

    ColumnLayout {
        anchors.fill: parent
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Icon {
                source: "document-multiple"
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
            }

            QQC2.Label {
                Layout.fillWidth: true
                text: root.totalSizeText.length > 0
                      ? qsTr("%n file(s) · %1", "", root.filePaths.length).arg(root.totalSizeText)
                      : qsTr("%n file(s) staged", "", root.filePaths.length)
                font.bold: true
                elide: Text.ElideRight
            }

            QQC2.ToolButton {
                visible: root.editable && !root.compact
                icon.name: "list-add"
                text: qsTr("Add")
                display: QQC2.AbstractButton.TextBesideIcon
                onClicked: root.addRequested()
            }

            QQC2.ToolButton {
                visible: root.editable
                icon.name: "edit-clear"
                text: qsTr("Clear")
                display: QQC2.AbstractButton.TextBesideIcon
                onClicked: root.clearRequested()
            }
        }

        Repeater {
            model: root.compact ? root.filePaths.slice(0, 4) : root.filePaths
            delegate: RowLayout {
                id: fileRow
                required property string modelData
                required property int index
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Icon {
                    source: "text-x-generic"
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    text: root.baseName(fileRow.modelData)
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                }

                QQC2.ToolButton {
                    visible: root.editable
                    icon.name: "list-remove"
                    Accessible.name: qsTr("Remove %1").arg(root.baseName(fileRow.modelData))
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.text: qsTr("Remove %1").arg(root.baseName(fileRow.modelData))
                    onClicked: root.removeRequested(fileRow.index)
                }
            }
        }

        QQC2.Label {
            visible: root.compact && root.filePaths.length > 4
            text: qsTr("+ %n more file(s)", "", root.filePaths.length - 4)
            color: Kirigami.Theme.disabledTextColor
            font.pointSize: Kirigami.Theme.smallFont.pointSize
        }
    }
}
