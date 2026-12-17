import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ApplicationWindow {
    id: root

    width: 640
    height: 780
    minimumWidth: 480
    minimumHeight: 560
    title: i18n("Multi-Finger Macro Pad")

    property var actionTypes: ["none", "keys", "text", "command", "click"]

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        Kirigami.Heading {
            Layout.fillWidth: true
            text: i18n("Multi-Finger Macro Pad")
            level: 1
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: i18n("Each finger fires its own action: index opens VS Code, middle opens Firefox, ring opens a terminal, thumb opens Dolphin, little closes everything. Edit per finger below (saved to %1).", configPath)
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 7
            radius: Kirigami.Units.cornerRadius
            color: "#1a1a1a"
            border.color: "#444444"
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.margins: Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.largeSpacing

                Kirigami.Icon {
                    Layout.preferredWidth: Kirigami.Units.iconSizes.large
                    Layout.preferredHeight: Kirigami.Units.iconSizes.large
                    source: "fingerprint"
                    isMask: true
                    color: "#ffffff"
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: fingerService.statusText
                        color: "#ffffff"
                        font.weight: Font.Bold
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: fingerService.lastEvent
                        color: "#aaaaaa"
                    }
                    Label {
                        text: i18n("Recognized: %1", fingerService.matchCount)
                        color: "#ffffff"
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: i18n("Mode: %1", fingerService.modeText)
                        color: "#aaaaaa"
                        font.pixelSize: Kirigami.Theme.smallFont.pixelSize
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            Button {
                text: fingerService.running ? i18n("Stop listening") : i18n("Start listening")
                icon.name: fingerService.running ? "media-playback-stop" : "media-playback-start"
                onClicked: {
                    if (fingerService.running)
                        fingerService.stop();
                    else
                        fingerService.start();
                }
            }

            Button {
                text: i18n("Refresh fingers")
                icon.name: "view-refresh"
                onClicked: fingerService.refreshEnrolled()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Label {
                text: i18n("Finger actions:")
                font.weight: Font.Medium
            }

            Label {
                visible: fingerService.enrolledFingers.length === 0
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: i18n("None yet. Enroll each finger you want to use (run fprintd-enroll once per finger, or use KDE System Settings).")
                color: Kirigami.Theme.negativeTextColor
            }

            Repeater {
                model: fingerService.enrolledFingers

                delegate: Rectangle {
                    required property string modelData

                    property var action: fingerService.actionFor(modelData)
                    property string finger: modelData

                    Layout.fillWidth: true
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 4.2
                    radius: Kirigami.Units.cornerRadius
                    color: "#222222"
                    border.color: "#444444"
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: Kirigami.Units.smallSpacing
                        spacing: Kirigami.Units.smallSpacing

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.smallSpacing

                            Label {
                                text: finger
                                color: "#ffffff"
                                font.weight: Font.Bold
                            }

                            ComboBox {
                                id: typeBox
                                Layout.fillWidth: true
                                model: root.actionTypes
                                currentIndex: Math.max(0, root.actionTypes.indexOf(action.type))
                            }

                            CheckBox {
                                id: enabledBox
                                text: i18n("On")
                                checked: action.enabled
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.smallSpacing

                            TextField {
                                id: valueField
                                Layout.fillWidth: true
                                text: action.value
                                placeholderText: i18n("ctrl+alt+t  |  text to type  |  command  |  left/right/middle/double")
                                color: "#ffffff"
                            }

                            Button {
                                text: i18n("Test")
                                onClicked: {
                                    fingerService.setAction(finger, typeBox.currentText, valueField.text, enabledBox.checked);
                                    fingerService.testFinger(finger);
                                }
                            }
                            Button {
                                text: i18n("Save")
                                onClicked: {
                                    fingerService.setAction(finger, typeBox.currentText, valueField.text, enabledBox.checked);
                                    fingerService.saveConfig();
                                }
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Label {
                text: i18n("Event log:")
                font.weight: Font.Medium
            }

            Repeater {
                model: fingerService.log.slice(0, 8)

                delegate: Label {
                    required property string modelData
                    Layout.fillWidth: true
                    text: modelData
                    elide: Text.ElideRight
                    color: Kirigami.Theme.disabledTextColor
                    font.pixelSize: Kirigami.Theme.smallFont.pixelSize
                }
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: i18n("Requires the ydotool daemon: systemctl --user start ydotool. In Verify-probe mode keep tapping the same finger until it is probed. Stop listening before unlocking the screen with your finger, since only one client can use the reader at a time.")
            color: Kirigami.Theme.disabledTextColor
            font.pixelSize: Kirigami.Theme.smallFont.pixelSize
        }

        Item {
            Layout.fillHeight: true
        }
    }
}
