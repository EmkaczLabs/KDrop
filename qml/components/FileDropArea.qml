pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Rectangle {
    id: root

    property var urlDecoder: null
    property bool enabledDrop: true
    signal filesDropped(var paths)
    signal browseRequested()

    implicitHeight: Kirigami.Units.gridUnit * 5.2
    Layout.fillWidth: true
    radius: Kirigami.Units.cornerRadius
    color: dropArea.containsDrag
           ? Qt.rgba(Kirigami.Theme.highlightColor.r, Kirigami.Theme.highlightColor.g, Kirigami.Theme.highlightColor.b, 0.14)
           : Kirigami.Theme.alternateBackgroundColor
    border.width: dropArea.containsDrag ? 2 : 1
    border.color: dropArea.containsDrag
                  ? Kirigami.Theme.highlightColor
                  : Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.18)

    Behavior on border.width {
        NumberAnimation { duration: 120 }
    }

    DropArea {
        id: dropArea
        anchors.fill: parent
        enabled: root.enabledDrop
        onDropped: drop => {
            if (!drop.hasUrls)
                return
            const paths = []
            for (let i = 0; i < drop.urls.length; ++i) {
                const decoded = root.urlDecoder ? root.urlDecoder(drop.urls[i]) : ""
                if (decoded.length > 0)
                    paths.push(decoded)
            }
            if (paths.length > 0)
                root.filesDropped(paths)
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.mediumSpacing
        spacing: Kirigami.Units.mediumSpacing

        Kirigami.Icon {
            source: dropArea.containsDrag ? "insert-link" : "document-send"
            Layout.preferredWidth: Kirigami.Units.iconSizes.medium
            Layout.preferredHeight: Kirigami.Units.iconSizes.medium
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            QQC2.Label {
                Layout.fillWidth: true
                text: dropArea.containsDrag ? qsTr("Drop files to stage them") : qsTr("Drag files here to share")
                font.bold: true
                elide: Text.ElideRight
            }

            QQC2.Label {
                Layout.fillWidth: true
                text: qsTr("Files are staged first and only sent after you choose a device.")
                color: Kirigami.Theme.disabledTextColor
                font.pointSize: Kirigami.Theme.smallFont.pointSize
                wrapMode: Text.Wrap
            }
        }

        QQC2.Button {
            text: qsTr("Select files…")
            icon.name: "document-open"
            onClicked: root.browseRequested()
        }
    }
}
