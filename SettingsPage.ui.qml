import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Effects

Item {
    id: root
    width: Constants.width
    height: Constants.height
    property alias themeGroup: themeGroup
    property alias languageGroup: languageGroup
    property var moodleClient: null
    property alias moodleUrlField: moodleUrlField
    property alias moodleConnectButton: moodleConnectButton
    property alias moodleCancelButton: moodleCancelButton
    property alias moodleSyncButton: moodleSyncButton
    property alias moodleDisconnectButton: moodleDisconnectButton

    Rectangle {
        id: page
        anchors.fill: parent
        color: "transparent"

        Rectangle {
            id: contentArea
            anchors.fill: parent
            color: "transparent"

            Flickable {
                anchors.fill: parent
                anchors.leftMargin: Constants.padding
                anchors.rightMargin: Constants.padding
                topMargin: topBlurStrip.height + 8
                bottomMargin: 114
                contentWidth: width
                contentHeight: settingsLayout.implicitHeight + 20
                clip: true
                boundsBehavior: Flickable.DragAndOvershootBounds

                ColumnLayout {
                    id: settingsLayout
                    width: parent.width - 8
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 18

                    // ── Scholar Profile Liquid Glass Card ──
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: profileRow.implicitHeight + 28
                        radius: 20

                        gradient: Gradient {
                            GradientStop {
                                position: 0.0
                                color: Constants.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(1, 1, 1, 0.92)
                            }
                            GradientStop {
                                position: 1.0
                                color: Constants.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(1, 1, 1, 0.80)
                            }
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: parent.radius
                            color: Constants.card
                            opacity: Constants.isDark ? 0.45 : 0.25
                        }

                        border.width: 1
                        border.color: Constants.isDark ? Qt.rgba(1, 1, 1, 0.15) : Qt.rgba(0, 0, 0, 0.08)

                        RowLayout {
                            id: profileRow
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 14

                            // Student Avatar Orb
                            Rectangle {
                                Layout.preferredWidth: 54
                                Layout.preferredHeight: 54
                                radius: 27
                                color: Constants.primary
                                opacity: 0.88

                                Image {
                                    anchors.centerIn: parent
                                    source: "icons/graduation.svg"
                                    sourceSize.width: 26
                                    sourceSize.height: 26
                                    fillMode: Image.PreserveAspectFit
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Text {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: root.moodleClient && root.moodleClient.connected
                                        ? root.moodleClient.fullName : qsTr("Academic Scholar")
                                    color: Constants.foreground
                                    font.pixelSize: Constants.titleSize - 4
                                    font.bold: true
                                    font.family: Constants.fontFamily
                                }

                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: root.moodleClient && root.moodleClient.connected
                                        ? qsTr("Connected to Moodle") : qsTr("Your assignments, in one place")
                                    color: Constants.mutedForeground
                                    font.pixelSize: Constants.captionSize
                                    font.family: Constants.fontFamily
                                }
                            }
                        }
                    }

                    // Moodle connection controls; actions are wired in Main.qml.
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: moodleLayout.implicitHeight + 32
                        radius: 20
                        color: Constants.card
                        border.width: 1
                        border.color: Constants.border

                        ColumnLayout {
                            id: moodleLayout
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 12

                            Text {
                                Layout.fillWidth: true
                                text: qsTr("UNIVERSITY CONNECTION")
                                font.family: Constants.fontFamily
                                font.pixelSize: Constants.captionSize
                                font.weight: Font.DemiBold
                                color: Constants.mutedForeground
                                wrapMode: Text.Wrap
                            }

                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Connect Moodle to import your assignments. Sign in securely in your browser.")
                                font.family: Constants.fontFamily
                                font.pixelSize: Constants.captionSize
                                color: Constants.foreground
                                wrapMode: Text.Wrap
                            }

                            TextField {
                                id: moodleUrlField
                                objectName: "moodleUrlField"
                                Layout.fillWidth: true
                                implicitHeight: 48
                                text: root.moodleClient ? root.moodleClient.apiBaseUrl : ""
                                placeholderText: qsTr("Moodle plugin address")
                                enabled: root.moodleClient && !root.moodleClient.connected && !root.moodleClient.pairing
                                selectByMouse: true
                                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                                font.family: Constants.fontFamily
                                font.pixelSize: Constants.captionSize
                                color: Constants.foreground
                                placeholderTextColor: Constants.mutedForeground
                                leftPadding: 12
                                rightPadding: 12
                                background: Rectangle {
                                    radius: 12
                                    color: Constants.background
                                    border.color: moodleUrlField.activeFocus ? Constants.primary : Constants.border
                                    border.width: 1
                                }
                                Accessible.name: qsTr("Moodle plugin address")
                            }

                            BusyIndicator {
                                Layout.alignment: Qt.AlignHCenter
                                implicitWidth: 32
                                implicitHeight: 32
                                running: root.moodleClient && (root.moodleClient.pairing || root.moodleClient.syncing)
                                visible: running
                            }

                            Text {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: root.moodleClient ? root.moodleClient.statusMessage : ""
                                font.family: Constants.fontFamily
                                font.pixelSize: Constants.captionSize
                                color: Constants.mutedForeground
                                wrapMode: Text.Wrap
                            }

                            Text {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: root.moodleClient ? root.moodleClient.lastError : ""
                                font.family: Constants.fontFamily
                                font.pixelSize: Constants.captionSize
                                color: Constants.destructive
                                wrapMode: Text.Wrap
                            }

                            Text {
                                Layout.fillWidth: true
                                visible: root.moodleClient && root.moodleClient.connected && text.length > 0
                                text: root.moodleClient && !isNaN(root.moodleClient.lastSuccessfulSync.getTime())
                                    ? qsTr("Last synced: %1").arg(Qt.formatDateTime(root.moodleClient.lastSuccessfulSync, "yyyy-MM-dd HH:mm")) : ""
                                font.family: Constants.fontFamily
                                font.pixelSize: Constants.captionSize - 1
                                color: Constants.mutedForeground
                                wrapMode: Text.Wrap
                            }

                            GlassButton {
                                id: moodleConnectButton
                                objectName: "moodleConnectButton"
                                Layout.fillWidth: true
                                text: qsTr("Connect Moodle")
                                primary: true
                                visible: root.moodleClient && !root.moodleClient.connected && !root.moodleClient.pairing
                            }

                            GlassButton {
                                id: moodleCancelButton
                                objectName: "moodleCancelButton"
                                Layout.fillWidth: true
                                text: qsTr("Cancel connection")
                                visible: root.moodleClient && root.moodleClient.pairing
                            }

                            GlassButton {
                                id: moodleSyncButton
                                objectName: "moodleSyncButton"
                                Layout.fillWidth: true
                                text: qsTr("Sync now")
                                primary: true
                                visible: root.moodleClient && root.moodleClient.connected
                                enabled: root.moodleClient && !root.moodleClient.syncing
                                opacity: enabled ? 1 : 0.5
                            }

                            GlassButton {
                                id: moodleDisconnectButton
                                objectName: "moodleDisconnectButton"
                                Layout.fillWidth: true
                                text: qsTr("Disconnect Moodle")
                                visible: root.moodleClient && root.moodleClient.connected
                            }
                        }
                    }

                    // ── SECTION 1: Appearance & Themes ──
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            font.family: Constants.fontFamily
                            text: qsTr("APPEARANCE & THEMES")
                            color: Constants.mutedForeground
                            font.pixelSize: Constants.captionSize - 1
                            font.weight: Font.DemiBold
                            Layout.leftMargin: 6
                        }

                        ButtonGroup { id: themeGroup; exclusive: false }

                        GridLayout {
                            columns: 3
                            rowSpacing: Constants.spacing
                            columnSpacing: Constants.spacing
                            Layout.fillWidth: true

                            ThemeButton { themeIndex: 0; Layout.fillWidth: true; ButtonGroup.group: themeGroup }
                            ThemeButton { themeIndex: 1; Layout.fillWidth: true; ButtonGroup.group: themeGroup }
                            ThemeButton { themeIndex: 2; Layout.fillWidth: true; ButtonGroup.group: themeGroup }
                            ThemeButton { themeIndex: 3; Layout.fillWidth: true; ButtonGroup.group: themeGroup }
                            ThemeButton { themeIndex: 4; Layout.fillWidth: true; ButtonGroup.group: themeGroup }
                            ThemeButton { themeIndex: 5; Layout.fillWidth: true; ButtonGroup.group: themeGroup }
                            ThemeButton { themeIndex: 6; Layout.fillWidth: true; ButtonGroup.group: themeGroup }
                        }
                    }

                    // ── SECTION 2: Language & Region ──
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            font.family: Constants.fontFamily
                            text: qsTr("LANGUAGE & REGION")
                            color: Constants.mutedForeground
                            font.pixelSize: Constants.captionSize - 1
                            font.weight: Font.DemiBold
                            Layout.leftMargin: 6
                        }

                        ButtonGroup { id: languageGroup; exclusive: false }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Constants.spacing
                            LanguageButton { languageIndex: 0; Layout.fillWidth: true; ButtonGroup.group: languageGroup }
                            LanguageButton { languageIndex: 1; Layout.fillWidth: true; ButtonGroup.group: languageGroup }
                        }
                    }

                    // ── SECTION 3: App Info & Version ──
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 48
                        radius: 14
                        color: Constants.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.03)
                        border.width: 1
                        border.color: Constants.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.05)

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 16
                            Text {
                                text: qsTr("Assignment Manager Liquid Glass Edition")
                                color: Constants.mutedForeground
                                font.pixelSize: Constants.captionSize - 1
                                font.family: Constants.fontFamily
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: "v2.0"
                                color: Constants.primary
                                font.pixelSize: Constants.captionSize - 1
                                font.bold: true
                                font.family: Constants.fontFamily
                            }
                        }
                    }

                    Item { implicitHeight: 12 }
                }
            }
        }

        // Top progressive blur strip with Settings title
        Item {
            id: topBlurStrip
            z: 10
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: settingsText.implicitHeight + Constants.padding * 2.5

            ShaderEffectSource {
                id: topStripSource
                anchors.fill: parent
                sourceItem: contentArea
                sourceRect: Qt.rect(0, 0, topBlurStrip.width, topBlurStrip.height)
                textureSize: Qt.size(Math.max(1, width * 0.5), Math.max(1, height * 0.5))
                live: true
                visible: false
            }

            Rectangle {
                id: topStripMask
                anchors.fill: parent
                layer.enabled: true
                visible: false
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#FFFFFFFF" }
                    GradientStop { position: 1.0; color: "#00FFFFFF" }
                }
            }

            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Constants.background }
                    GradientStop { position: 1.0; color: "#00000000" }
                }
                opacity: 0.55
            }

            MultiEffect {
                anchors.fill: parent
                source: topStripSource
                autoPaddingEnabled: false
                blurEnabled: true
                blur: 0.7
                blurMax: 50
                saturation: 0.15
                maskEnabled: true
                maskSource: topStripMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }

            Text {
                font.family: Constants.fontFamily
                id: settingsText
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: Constants.padding
                text: qsTr("Settings")
                color: Constants.foreground
                font.pixelSize: Constants.titleSize + 16
                font.bold: true
            }
        }
    }
}
