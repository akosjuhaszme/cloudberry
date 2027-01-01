// SPDX-License-Identifier: MIT
import bb.cascades 1.4

// A small form. Its button opens the phone's own mail composer with the
// message filled in; nothing is sent until the user presses Send there.
// The log goes in only when the switch is on.
Page {
    id: feedbackPage
    titleBar: TitleBar {
        title: qsTr("Bug report / feedback")
    }
    ScrollView {
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            bottomPadding: ui.du(3)
            InfoSection {
                title: qsTr("How it works")
                text: qsTr("This opens an e-mail to %1. You see the whole message before you send it. English or Hungarian is fine.").arg(_feedback.address)
            }
            Header {
                title: qsTr("Details")
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                topPadding: ui.du(1.5)
                bottomPadding: ui.du(2)
                DropDown {
                    id: kind
                    title: qsTr("Category")
                    horizontalAlignment: HorizontalAlignment.Fill
                    // The values go into the subject of the e-mail, always in English.
                    Option {
                        text: qsTr("Bug report")
                        value: "bug report"
                        selected: true
                    }
                    Option {
                        text: qsTr("Idea")
                        value: "idea"
                    }
                    Option {
                        text: qsTr("Question")
                        value: "question"
                    }
                }
                TextField {
                    id: subjectField
                    hintText: qsTr("Short subject")
                }
                TextArea {
                    id: details
                    horizontalAlignment: HorizontalAlignment.Fill
                    minHeight: ui.du(20)
                    hintText: kind.selectedIndex == 0 ? qsTr("What happened? What did you do just before, and what did you expect?") : qsTr("Describe it in a few sentences")
                }
                Label {
                    text: qsTr("Added by itself: %1").arg(_feedback.system)
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                }
            }
            Header {
                title: qsTr("Technical options")
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                topPadding: ui.du(1.5)
                bottomPadding: ui.du(2)
                Container {
                    layout: DockLayout { }
                    horizontalAlignment: HorizontalAlignment.Fill
                    Label {
                        text: qsTr("Add the app's log")
                        verticalAlignment: VerticalAlignment.Center
                    }
                    ToggleButton {
                        id: logToggle
                        horizontalAlignment: HorizontalAlignment.Right
                        checked: false
                    }
                }
                Label {
                    text: qsTr("The log shows what the app did. It helps when something went wrong. File names, addresses and links in it are hidden.")
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                }
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                bottomPadding: ui.du(3)
                Button {
                    text: qsTr("Open the e-mail")
                    horizontalAlignment: HorizontalAlignment.Fill
                    onClicked: _feedback.write(kind.selectedValue, subjectField.text, details.text, logToggle.checked ? _mega.logText + (_files.logText() != "" ? "\n\n" + "File Manager service:" + "\n" + _files.logText() : "") : "")
                }
                Label {
                    text: _feedback.error
                    visible: _feedback.error != ""
                    multiline: true
                }
            }
            InfoSection {
                title: qsTr("No e-mail on this phone?")
                text: qsTr("Scan this code with another device to open the form on GitHub. It needs a GitHub account, and what you write there is public.")
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                ImageView {
                    imageSource: "asset:///images/feedback_qr.png"
                    horizontalAlignment: HorizontalAlignment.Center
                    scalingMethod: ScalingMethod.AspectFit
                    preferredWidth: 370
                    preferredHeight: 370
                }
                Label {
                    text: _feedback.formUrl.replace("https://", "")
                    multiline: true
                    horizontalAlignment: HorizontalAlignment.Center
                    textStyle.textAlign: TextAlign.Center
                }
            }
        }
    }
}
