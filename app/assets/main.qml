// SPDX-License-Identifier: MIT
import bb.cascades 1.4
import bb.cascades.pickers 1.0
import bb.system 1.2

// Where things are (the same rule in all Berry apps):
// - tabs: the clouds; - action bar and its menu: what can be done with the open folder;
// - holding an item: what can be done with that item; - swipe down from the top: the whole app.
// Nothing is in two of these places.
TabbedPane {
    id: app
    showTabsOnActionBar: false

    function push(page) {
        activeTab.content.push(page);
    }
    function closed(page) {
        if (page.disposable)
            page.destroy();
    }
    onActiveTabChanged: {
        if (activeTab == dropboxTab)
            _cloud.show("dropbox");
        else if (activeTab == icloudTab)
            _cloud.show("icloud");
    }
    // Files from another app's Share menu are uploaded from the MEGA tab.
    property string sharedText: _mega.sharedText
    onSharedTextChanged: {
        if (sharedText != "")
            app.activeTab = megaTab;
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
            id: backupPageDefinition
            source: "asset:///BackupPage.qml"
        },
        ComponentDefinition {
            id: settingsPageDefinition
            source: "asset:///SettingsPage.qml"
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
            id: signOutDialog
            title: qsTr("Sign out of MEGA?")
            body: qsTr("Background sync stops. Your files stay on MEGA and on the phone.")
            confirmButton.label: qsTr("Sign out")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection)
                    _mega.logout();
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
            onTriggered: {
                var about = aboutPageDefinition.createObject();
                about.navPane = app;
                app.push(about);
            }
        }
        settingsAction: SettingsActionItem {
            title: qsTr("Settings")
            onTriggered: {
                var settings = settingsPageDefinition.createObject();
                settings.navPane = app.activeTab.content;
                app.push(settings);
            }
        }
        actions: [
            ActionItem {
                title: qsTr("Phone backup")
                imageSource: "asset:///images/ic_backup.png"
                onTriggered: app.push(backupPageDefinition.createObject())
            }
        ]
    }

    Tab {
        id: megaTab
        title: "MEGA"
        imageSource: "asset:///images/ic_cloud.png"
        NavigationPane {
            onPopTransitionEnded: app.closed(page)
Page {
    id: page
    titleBar: TitleBar {
        title: _mega.loggedIn ? "MEGA · " + _mega.folderTitle : "MEGA"
    }
    // The letters of the phone's own apps. They do not fire while a text field has focus.
    shortcuts: [
        Shortcut { key: "t"; onTriggered: fileList.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.Smooth) },
        Shortcut { key: "b"; onTriggered: fileList.scrollToPosition(ScrollPosition.End, ScrollAnimation.Smooth) },
        // C: add files, U: up one folder, R: refresh, M: the File Manager page.
        Shortcut { key: "c"; onTriggered: if (_mega.loggedIn && !_mega.downloading) page.pickUpload() },
        Shortcut { key: "u"; onTriggered: if (_mega.loggedIn && _mega.canGoUp) _mega.goUp() },
        Shortcut { key: "r"; onTriggered: if (_mega.loggedIn && !_mega.busy) _mega.refresh() },
        Shortcut { key: "m"; onTriggered: app.push(drivePageDefinition.createObject()) }
    ]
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
            onTriggered: page.pickUpload()
        },
        ActionItem {
            title: qsTr("Refresh")
            imageSource: "asset:///images/ic_refresh.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            enabled: _mega.loggedIn && !_mega.busy
            onTriggered: _mega.refresh()
        },
        MultiSelectActionItem {
            multiSelectHandler: fileList.multiSelectHandler
        },
        ActionItem {
            title: qsTr("New folder")
            imageSource: "asset:///images/ic_new_folder.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _mega.loggedIn && _mega.canUpload && !_mega.busy
            onTriggered: {
                folderPrompt.inputField.defaultText = "";
                folderPrompt.show();
            }
        },
        ActionItem {
            title: _mega.sortText
            imageSource: "asset:///images/ic_sort.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _mega.loggedIn
            onTriggered: _mega.nextSort()
        },
        ActionItem {
            title: qsTr("Rubbish bin")
            imageSource: "asset:///images/ic_bin.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _mega.loggedIn && !_mega.inRubbish
            onTriggered: _mega.showRubbish()
        },
        ActionItem {
            title: qsTr("Sign out")
            imageSource: "asset:///images/ic_sign_out.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: _mega.loggedIn
            onTriggered: signOutDialog.show()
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
                    onClicked: app.activeTab = dropboxTab
                }
                Button {
                    text: "iCloud Drive"
                    onClicked: app.activeTab = icloudTab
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
        // Only while something is being moved.
        Container {
            visible: _mega.moveCount > 0
            Label {
                text: _mega.canMoveHere ? qsTr("Move %1 selected into “%2”?").arg(_mega.moveCount).arg(_mega.folderTitle)
                                        : qsTr("Moving %1 selected: open the folder they should go to.").arg(_mega.moveCount)
                multiline: true
            }
            Container {
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
                Button {
                    text: qsTr("Move here")
                    enabled: _mega.canMoveHere
                    onClicked: _mega.moveHere()
                }
                Button {
                    text: qsTr("Cancel")
                    onClicked: _mega.cancelMove()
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
            text: qsTr("Cancel transfer")
            visible: _mega.downloading
            onClicked: _mega.cancelDownload()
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
                // Each kind of item has only the actions that work on it.
                ListItemComponent {
                    type: "folder"
                    StandardListItem {
                        id: folderItem
                        title: ListItemData.title
                        description: ListItemData.description
                        status: (ListItemData.offline ? "★ " : "") + "›"
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                ActionItem {
                                    title: ListItemData.offline ? qsTr("Not always available") : qsTr("Always available")
                                    imageSource: "asset:///images/ic_star.png"
                                    onTriggered: folderItem.ListItem.view.actOn(ListItemData.offline ? "online" : "offline", folderItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Move")
                                    imageSource: "asset:///images/ic_move.png"
                                    onTriggered: folderItem.ListItem.view.actOn("move", folderItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Rename")
                                    imageSource: "asset:///images/ic_rename.png"
                                    onTriggered: folderItem.ListItem.view.actOn("rename", folderItem.ListItem.indexPath)
                                }
                                DeleteActionItem {
                                    title: qsTr("Move to Rubbish bin")
                                    onTriggered: folderItem.ListItem.view.actOn("trash", folderItem.ListItem.indexPath)
                                }
                            }
                        ]
                    }
                },
                // A file in the Cloud Drive.
                ListItemComponent {
                    type: "file"
                    StandardListItem {
                        id: fileItem
                        title: ListItemData.title
                        description: ListItemData.description
                        status: ListItemData.offline ? "★" : ""
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                ActionItem {
                                    title: qsTr("Download")
                                    imageSource: "asset:///images/ic_download.png"
                                    onTriggered: fileItem.ListItem.view.actOn("download", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Share public link")
                                    imageSource: "asset:///images/ic_share.png"
                                    onTriggered: fileItem.ListItem.view.actOn("share", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Copy public link")
                                    imageSource: "asset:///images/ic_link.png"
                                    onTriggered: fileItem.ListItem.view.actOn("link", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Turn public link off")
                                    imageSource: "asset:///images/ic_link_off.png"
                                    onTriggered: fileItem.ListItem.view.actOn("unlink", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: ListItemData.offline ? qsTr("Not always available") : qsTr("Always available")
                                    imageSource: "asset:///images/ic_star.png"
                                    onTriggered: fileItem.ListItem.view.actOn(ListItemData.offline ? "online" : "offline", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Move")
                                    imageSource: "asset:///images/ic_move.png"
                                    onTriggered: fileItem.ListItem.view.actOn("move", fileItem.ListItem.indexPath)
                                }
                                ActionItem {
                                    title: qsTr("Rename")
                                    imageSource: "asset:///images/ic_rename.png"
                                    onTriggered: fileItem.ListItem.view.actOn("rename", fileItem.ListItem.indexPath)
                                }
                                DeleteActionItem {
                                    title: qsTr("Move to Rubbish bin")
                                    onTriggered: fileItem.ListItem.view.actOn("trash", fileItem.ListItem.indexPath)
                                }
                            }
                        ]
                    }
                },
                // A file or folder in the Rubbish bin.
                ListItemComponent {
                    type: "binned"
                    StandardListItem {
                        id: binnedItem
                        title: ListItemData.title
                        description: ListItemData.description
                        status: ListItemData.folder ? "›" : ""
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                ActionItem {
                                    title: qsTr("Restore")
                                    imageSource: "asset:///images/ic_restore.png"
                                    onTriggered: binnedItem.ListItem.view.actOn("restore", binnedItem.ListItem.indexPath)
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
                        imageSource: "asset:///images/ic_download.png"
                        onTriggered: _mega.downloadMany(page.selectedHandles())
                    },
                    ActionItem {
                        title: qsTr("Move")
                        imageSource: "asset:///images/ic_move.png"
                        enabled: !_mega.inRubbish
                        onTriggered: _mega.startMove(page.selectedHandles())
                    },
                    ActionItem {
                        title: qsTr("Always available")
                        imageSource: "asset:///images/ic_star.png"
                        enabled: !_mega.inRubbish
                        onTriggered: _mega.setOffline(page.selectedHandles(), true)
                    },
                    ActionItem {
                        title: qsTr("Restore")
                        imageSource: "asset:///images/ic_restore.png"
                        enabled: _mega.inRubbish
                        onTriggered: _mega.restoreItems(page.selectedHandles())
                    },
                    DeleteActionItem {
                        title: qsTr("Move to Rubbish bin")
                        enabled: !_mega.inRubbish
                        onTriggered: page.confirmTrash(page.selectedHandles())
                    }
                ]
            }
            onSelectionChanged: {
                var n = fileList.selectionList().length;
                fileList.multiSelectHandler.status = n > 0 ? qsTr("%1 selected").arg(n) : qsTr("Select items");
            }
            function itemType(data, indexPath) {
                if (data.pending)
                    return "pending";
                if (_mega.inRubbish)
                    return "binned";
                return data.folder ? "folder" : "file";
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
    }

    Tab {
        id: dropboxTab
        title: "Dropbox"
        imageSource: "asset:///images/ic_cloud.png"
        NavigationPane {
            onPopTransitionEnded: app.closed(page)
            CloudPage {
            }
        }
    }

    Tab {
        id: icloudTab
        title: "iCloud Drive"
        imageSource: "asset:///images/ic_cloud.png"
        NavigationPane {
            onPopTransitionEnded: app.closed(page)
            CloudPage {
            }
        }
    }
}
