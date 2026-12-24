// SPDX-License-Identifier: MIT
import bb.cascades 1.4
import bb.cascades.pickers 1.0

NavigationPane {
    id: nav
    attachedObjects: [
        ComponentDefinition {
            id: aboutPageDefinition
            source: "asset:///AboutPage.qml"
        },
        ComponentDefinition {
            id: logPageDefinition
            source: "asset:///LogPage.qml"
        },
        FilePicker {
            id: uploadPicker
            type: FileType.Other
            title: qsTr("Upload to MEGA")
            onFileSelected: _mega.upload(selectedFiles[0])
        }
    ]

    // BB10 application menu (swipe down from the top).
    Menu.definition: MenuDefinition {
        helpAction: HelpActionItem {
            title: qsTr("About")
            onTriggered: nav.push(aboutPageDefinition.createObject())
        }
        actions: [
            ActionItem {
                title: qsTr("Log")
                onTriggered: nav.push(logPageDefinition.createObject())
            }
        ]
    }

Page {
    id: page
    titleBar: TitleBar {
        title: _mega.loggedIn ? "CloudBerry · " + _mega.folderTitle : "CloudBerry"
    }
    actions: [
        ActionItem {
            title: qsTr("Up")
            imageSource: "asset:///images/ic_prev.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            enabled: _mega.loggedIn && _mega.canGoUp
            onTriggered: _mega.goUp()
        },
        ActionItem {
            title: qsTr("Upload")
            imageSource: "asset:///images/ic_upload.png"
            ActionBar.placement: ActionBarPlacement.Signature
            enabled: _mega.loggedIn && !_mega.downloading
            onTriggered: {
                if (_mega.canUploadHere())
                    uploadPicker.open();
                else
                    _mega.upload("");
            }
        },
        ActionItem {
            title: qsTr("Refresh")
            imageSource: "asset:///images/ic_refresh.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            enabled: _mega.loggedIn && !_mega.busy
            onTriggered: _mega.refresh()
        },
        ActionItem {
            title: qsTr("Cancel transfer")
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _mega.downloading
            onTriggered: _mega.cancelDownload()
        },
        ActionItem {
            title: qsTr("Rubbish bin")
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _mega.loggedIn
            onTriggered: _mega.showRubbish()
        },
        ActionItem {
            title: qsTr("Sign out")
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _mega.loggedIn
            onTriggered: _mega.logout()
        },
        ActionItem {
            title: qsTr("Log")
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: nav.push(logPageDefinition.createObject())
        }
    ]

    Container {
        leftPadding: ui.du(2)
        rightPadding: ui.du(2)
        topPadding: ui.du(2)

        Container {
            id: loginBox
            visible: !_mega.loggedIn
            Label {
                text: qsTr("Sign in to MEGA. Your password is only used to sign in and is not stored.")
                multiline: true
            }
            TextField {
                id: emailField
                hintText: qsTr("E-mail")
                text: _mega.email
                inputMode: TextFieldInputMode.EmailAddress
            }
            TextField {
                id: passwordField
                hintText: qsTr("Password")
                inputMode: TextFieldInputMode.Password
                input.submitKey: SubmitKey.Submit
                input.onSubmitted: page.signIn()
            }
            Button {
                text: qsTr("Sign in")
                horizontalAlignment: HorizontalAlignment.Fill
                enabled: !_mega.busy
                onClicked: page.signIn()
            }
        }

        Label {
            text: _mega.downloadText
            visible: _mega.downloadText != ""
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SubtitleText
        }
        Label {
            text: _mega.status
            visible: _mega.status != ""
            multiline: true
        }
        ActivityIndicator {
            running: _mega.busy || _mega.downloading
            visible: _mega.busy || _mega.downloading
        }
        ListView {
            id: fileList
            visible: _mega.loggedIn
            dataModel: ArrayDataModel {
                id: fileModel
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        title: ListItemData.title
                        description: ListItemData.description
                        status: ListItemData.folder ? "›" : ""
                    }
                }
            ]
            onTriggered: {
                var item = fileModel.data(indexPath);
                if (item.folder)
                    _mega.openFolder(item.handle);
                else
                    _mega.download(item.handle);
            }
        }
    }

    function signIn() {
        _mega.login(emailField.text, passwordField.text);
        passwordField.text = "";
    }

    function fillList() {
        fileModel.clear();
        var list = _mega.items;
        for (var i = 0; i < list.length; ++i)
            fileModel.append(list[i]);
    }

    onCreationCompleted: {
        _mega.folderChanged.connect(page.fillList);
        page.fillList();
    }
}
}
