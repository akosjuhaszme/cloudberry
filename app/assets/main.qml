// SPDX-License-Identifier: MIT
import bb.cascades 1.4
import bb.cascades.pickers 1.0
import bb.system 1.2

NavigationPane {
    id: nav

    onPopTransitionEnded: {
        if (page.disposable)
            page.destroy();
    }

    // service: "dropbox" or "icloud"
    function openCloud(service) {
        _cloud.show(service);
        nav.push(cloudPageDefinition.createObject());
    }
    attachedObjects: [
        ComponentDefinition {
            id: aboutPageDefinition
            source: "asset:///AboutPage.qml"
        },
        ComponentDefinition {
            id: drivePageDefinition
            source: "asset:///DrivePage.qml"
        },
        ComponentDefinition {
            id: cloudPageDefinition
            source: "asset:///CloudPage.qml"
        },
        ComponentDefinition {
            id: backupPageDefinition
            source: "asset:///BackupPage.qml"
        },
        ComponentDefinition {
            id: logPageDefinition
            source: "asset:///LogPage.qml"
        },
        FilePicker {
            id: uploadPicker
            type: FileType.Other
            mode: FilePickerMode.PickerMultiple
            title: qsTr("Upload to MEGA")
            onFileSelected: _mega.uploadMany(selectedFiles)
        },
        SystemPrompt {
            id: folderPrompt
            title: qsTr("New folder")
            inputField.emptyText: qsTr("Folder name")
            confirmButton.label: qsTr("Make")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection) {
                    var why = _mega.newFolder(folderPrompt.inputFieldTextEntry());
                    if (why != "") {
                        folderToast.body = why;
                        folderToast.show();
                    }
                }
            }
        },
        SystemToast {
            id: folderToast
        },
        SystemPrompt {
            id: renamePrompt
            property string handle: ""
            title: qsTr("Rename")
            inputField.emptyText: qsTr("New name")
            confirmButton.label: qsTr("Rename")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection) {
                    var why = _mega.renameItem(renamePrompt.handle, renamePrompt.inputFieldTextEntry());
                    if (why != "") {
                        folderToast.body = why;
                        folderToast.show();
                    }
                }
            }
        },
        SystemDialog {
            id: trashDialog
            property variant pending: []
            title: qsTr("Move to Rubbish bin")
            confirmButton.label: qsTr("Move")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection)
                    _mega.trashItems(trashDialog.pending);
            }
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
                title: "Dropbox"
                onTriggered: nav.openCloud("dropbox")
            },
            ActionItem {
                title: "iCloud Drive"
                onTriggered: nav.openCloud("icloud")
            },
            ActionItem {
                title: qsTr("MEGA drive")
                onTriggered: nav.push(drivePageDefinition.createObject())
            },
            ActionItem {
                title: qsTr("Phone backup")
                onTriggered: nav.push(backupPageDefinition.createObject())
            },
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
    // The letters of the phone's own apps. They do not fire while a text field has focus.
    shortcuts: [
        Shortcut { key: "t"; onTriggered: fileList.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.Smooth) },
        Shortcut { key: "b"; onTriggered: fileList.scrollToPosition(ScrollPosition.End, ScrollAnimation.Smooth) },
        // C: add files, U: up one folder, R: refresh, M: the MEGA drive page.
        Shortcut { key: "c"; onTriggered: if (_mega.loggedIn && !_mega.downloading) page.pickUpload() },
        Shortcut { key: "u"; onTriggered: if (_mega.loggedIn && _mega.canGoUp) _mega.goUp() },
        Shortcut { key: "r"; onTriggered: if (_mega.loggedIn && !_mega.busy) _mega.refresh() },
        Shortcut { key: "m"; onTriggered: nav.push(drivePageDefinition.createObject()) }
    ]
    actions: [
        ActionItem {
            title: qsTr("Move here (%1)").arg(_mega.moveCount)
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _mega.canMoveHere
            onTriggered: _mega.moveHere()
        },
        ActionItem {
            title: qsTr("Cancel move")
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _mega.moveCount > 0
            onTriggered: _mega.cancelMove()
        },
        MultiSelectActionItem {
            multiSelectHandler: fileList.multiSelectHandler
        },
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
            onTriggered: page.pickUpload()
        },
        ActionItem {
            title: qsTr("New folder")
            enabled: _mega.loggedIn && _mega.canUpload && !_mega.busy
            onTriggered: {
                folderPrompt.inputField.defaultText = "";
                folderPrompt.show();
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
            title: _mega.sortText
            enabled: _mega.loggedIn
            onTriggered: _mega.nextSort()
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
            title: "Dropbox"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: nav.openCloud("dropbox")
        },
        ActionItem {
            title: "iCloud Drive"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: nav.openCloud("icloud")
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
                visible: !_mega.needCode
                hintText: qsTr("Password")
                inputMode: TextFieldInputMode.Password
                input.submitKey: SubmitKey.Submit
                input.onSubmitted: page.signIn()
            }
            Button {
                text: qsTr("Sign in")
                visible: !_mega.needCode
                horizontalAlignment: HorizontalAlignment.Fill
                enabled: !_mega.busy
                onClicked: page.signIn()
            }
            TextField {
                id: codeField
                visible: _mega.needCode
                hintText: qsTr("6-digit code from your authenticator app")
                inputMode: TextFieldInputMode.NumbersAndPunctuation
                input.submitKey: SubmitKey.Submit
                input.onSubmitted: page.sendCode()
            }
            Button {
                text: qsTr("Confirm code")
                visible: _mega.needCode
                horizontalAlignment: HorizontalAlignment.Fill
                enabled: !_mega.busy
                onClicked: page.sendCode()
            }
            Button {
                text: qsTr("Back")
                visible: _mega.needCode
                horizontalAlignment: HorizontalAlignment.Fill
                enabled: !_mega.busy
                onClicked: _mega.cancelCode()
            }
            Label {
                text: qsTr("Or open another cloud:")
            }
            Container {
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
                Button {
                    text: "Dropbox"
                    onClicked: nav.openCloud("dropbox")
                }
                Button {
                    text: "iCloud Drive"
                    onClicked: nav.openCloud("icloud")
                }
            }
        }

        // Files from another app's Share menu: open the right folder first, then upload.
        Container {
            visible: _mega.sharedText != ""
            Label {
                text: !_mega.loggedIn ? qsTr("Shared with CloudBerry: %1. Sign in to upload.").arg(_mega.sharedText)
                    : (_mega.canUpload ? qsTr("Upload %1 into “%2”? You can open another folder first.").arg(_mega.sharedText).arg(_mega.folderTitle)
                                       : qsTr("Shared with CloudBerry: %1. Open a folder in your Cloud Drive to upload.").arg(_mega.sharedText))
                multiline: true
            }
            Container {
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
                Button {
                    text: qsTr("Upload here")
                    enabled: _mega.loggedIn && _mega.canUpload
                    onClicked: _mega.uploadShared()
                }
                Button {
                    text: qsTr("Cancel")
                    onClicked: _mega.dropShared()
                }
            }
        }
        Label {
            text: _mega.driveStatus
            visible: _mega.driveSyncing
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        Label {
            text: _mega.downloadText
            visible: _mega.downloadText != ""
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SubtitleText
        }
        Button {
            text: qsTr("Open the downloaded file")
            visible: _mega.canOpenLast
            onClicked: _mega.openLast()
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
                    type: "pending"
                    StandardListItem {
                        title: ListItemData.title
                        description: ListItemData.description
                        status: ListItemData.gone ? "!" : "↑"
                    }
                },
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        id: fileItem
                        title: ListItemData.title
                        description: ListItemData.description
                        status: (ListItemData.offline ? "★ " : "") + (ListItemData.folder ? "›" : "")
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                ActionItem {
                                    title: qsTr("Download")
                                    enabled: !ListItemData.folder
                                    onTriggered: fileItem.ListItem.view.actOn("download", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Move")
                                    onTriggered: fileItem.ListItem.view.actOn("move", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Copy public link")
                                    enabled: !ListItemData.folder
                                    onTriggered: fileItem.ListItem.view.actOn("link", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Share public link")
                                    enabled: !ListItemData.folder
                                    onTriggered: fileItem.ListItem.view.actOn("share", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Rename")
                                    enabled: !ListItemData.pending
                                    onTriggered: fileItem.ListItem.view.actOn("rename", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Turn public link off")
                                    enabled: !ListItemData.folder
                                    onTriggered: fileItem.ListItem.view.actOn("unlink", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: ListItemData.offline ? qsTr("Not always available") : qsTr("Always available")
                                    onTriggered: fileItem.ListItem.view.actOn(ListItemData.offline ? "online" : "offline", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Restore")
                                    enabled: _mega.inRubbish && !ListItemData.pending
                                    onTriggered: fileItem.ListItem.view.actOn("restore", fileItem.ListItem.indexPath)
                                }
                                DeleteActionItem {
                                    title: qsTr("Move to Rubbish bin")
                                    onTriggered: fileItem.ListItem.view.actOn("trash", fileItem.ListItem.indexPath)
                                }
                            }
                        ]
                    }
                }
            ]
            multiSelectAction: MultiSelectActionItem {
            }
            multiSelectHandler {
                status: qsTr("Select items")
                actions: [
                    ActionItem {
                        title: qsTr("Download")
                        onTriggered: _mega.downloadMany(page.selectedHandles())
                    },
                    ActionItem {
                        title: qsTr("Move")
                        onTriggered: _mega.startMove(page.selectedHandles())
                    },
                    ActionItem {
                        title: qsTr("Always available")
                        onTriggered: _mega.setOffline(page.selectedHandles(), true)
                    },
                    ActionItem {
                        title: qsTr("Restore")
                        enabled: _mega.inRubbish
                        onTriggered: _mega.restoreItems(page.selectedHandles())
                    },
                    DeleteActionItem {
                        title: qsTr("Move to Rubbish bin")
                        onTriggered: page.confirmTrash(page.selectedHandles())
                    }
                ]
            }
            onSelectionChanged: {
                var n = fileList.selectionList().length;
                fileList.multiSelectHandler.status = n > 0 ? qsTr("%1 selected").arg(n) : qsTr("Select items");
            }
            function itemType(data, indexPath) {
                return data.pending ? "pending" : "";
            }
            function actOn(what, indexPath) {
                var h = [fileModel.data(indexPath).handle];
                if (what == "download")
                    _mega.downloadMany(h);
                else if (what == "move")
                    _mega.startMove(h);
                else if (what == "link")
                    _mega.copyLink(h[0]);
                else if (what == "share")
                    _mega.shareLink(h[0]);
                else if (what == "unlink")
                    _mega.removeLink(h[0]);
                else if (what == "restore")
                    _mega.restoreItems(h);
                else if (what == "rename") {
                    renamePrompt.handle = h[0];
                    renamePrompt.inputField.defaultText = fileModel.data(indexPath).title;
                    renamePrompt.show();
                } else if (what == "offline")
                    _mega.setOffline(h, true);
                else if (what == "online")
                    _mega.setOffline(h, false);
                else
                    page.confirmTrash(h);
            }
            onTriggered: {
                if (fileList.multiSelectHandler.active)
                    return;
                var item = fileModel.data(indexPath);
                if (item.pending) {
                    if (item.gone)
                        _mega.uploadAgain(item.title); // was deleted or moved on MEGA
                    else
                        _mega.syncDrive(); // upload it now
                    return;
                }
                if (item.folder)
                    _mega.openFolder(item.handle);
                else
                    _mega.download(item.handle);
            }
        }
    }

    function pickUpload() {
        if (_mega.canUploadHere())
            uploadPicker.open();
        else
            _mega.upload(""); // says why not
    }

    function sendCode() {
        _mega.loginCode(codeField.text);
        codeField.text = "";
    }

    function signIn() {
        _mega.login(emailField.text, passwordField.text);
        passwordField.text = "";
    }

    function selectedHandles() {
        var sel = fileList.selectionList();
        var out = [];
        for (var i = 0; i < sel.length; ++i)
            if (!fileModel.data(sel[i]).pending)
                out.push(fileModel.data(sel[i]).handle);
        return out;
    }

    function confirmTrash(handles) {
        if (handles.length == 0)
            return;
        if (_mega.inRubbish)
            return;
        trashDialog.pending = handles;
        trashDialog.body = handles.length == 1
            ? qsTr("Move this item to the MEGA Rubbish bin? You can restore it from there.")
            : qsTr("Move %1 items to the MEGA Rubbish bin? You can restore them from there.").arg(handles.length);
        trashDialog.show();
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
