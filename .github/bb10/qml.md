# QML: pages, lists, controls

More detail: `bb10-knowledge: upstream/bb10-skills/skills/bb10-cascades/SKILL.md`, `.../bb10-pitfalls/SKILL.md` and `.../bb10-pitfalls/references/lists.md`.

## Page skeleton
```qml
import bb.cascades 1.4
import bb.system 1.2

Page {
    id: page
    property variant navPane            // set by the caller before push()
    titleBar: TitleBar { title: qsTr("Title") }
    attachedObjects: [
        SystemToast { id: toast },
        ComponentDefinition { id: detailDefinition; source: "asset:///DetailPage.qml" }
    ]
    actions: [
        ActionItem {
            title: qsTr("Add")
            imageSource: "asset:///images/ic_add.png"
            ActionBar.placement: ActionBarPlacement.Signature
            onTriggered: {
                var next = detailDefinition.createObject();
                next.navPane = page.navPane;
                page.navPane.push(next);
            }
        }
    ]
    ScrollView {
        Container {
            leftPadding: ui.du(2); rightPadding: ui.du(2)
            Label { text: qsTr("Text"); multiline: true }
        }
    }
}
```
- Pop with `navPane.pop()`. In the `NavigationPane`: `onPopTransitionEnded: page.destroy();`, unless pages are reused.
- App menu (swipe down): `Menu.definition: MenuDefinition { settingsAction: SettingsActionItem { } helpAction: HelpActionItem { } }`
  on the root pane. What belongs there: design.md.
- A page must fill the screen: let the `ScrollView` or `ListView` stretch, otherwise it opens in a corner. [upstream]
- Use a page's real size from `LayoutUpdateHandler { onLayoutFrameChanged: ... layoutFrame.width }`. `ImageView` has no `width` or `height`.

## Lists
```qml
ListView {
    id: list
    dataModel: ArrayDataModel { id: model }
    function removeItem(id) { _app.remove(id); }
    listItemComponents: [
        ListItemComponent {
            type: ""
            StandardListItem {
                id: row
                title: ListItemData.title
                description: ListItemData.text
                contextActions: [
                    ActionSet {
                        DeleteActionItem { onTriggered: row.ListItem.view.removeItem(ListItemData.id) }
                    }
                ]
            }
        }
    ]
    onTriggered: {
        var item = model.data(indexPath);
    }
}
```
- Context properties (`_app`) and ids of the page are not visible inside a row. Everything goes through `ListItem.view`.
- Kinds of rows with different actions: one `ListItemComponent` per type and a `function itemType(data, indexPath)` on the list.
- Grid: `layout: GridListLayout { columnCount: 3 }`. Headers in it need `headerMode: ListHeaderMode.Standard`. [upstream]
- Scroll: `list.scrollToPosition(ScrollPosition.Beginning, ScrollAnimation.Smooth)`. A `ScrollView` has only `scrollToPoint`.

## Controls
- Show or change a setting: bind the value from C++, and in the handler write it back only if it differs:
  `onSelectedIndexChanged: if (drop.selectedIndex >= 0 && drop.selectedValue != _app.limit) _app.limit = drop.selectedValue;`
- Links: `content.flags: TextContentFlag.ActiveText`. Tappable words inside a text: `activeTextHandler` with `event.abort()`. [phone]
- Password or number field: `TextField { inputMode: TextFieldInputMode.Password }`. `SystemPrompt.inputField.inputMode` takes
  `SystemUiInputMode`.
- Plurals: no `%n` without an English catalogue, it prints "5 item(s)". Use two texts. [phone]
- Undo for a delete: a bar on the page that stays, not a toast. Toasts are gone too fast. [phone]
- A state the user switches (shuffle, repeat) belongs on the page, not in the action bar; there it was not found. [phone]
- An image file of the app's own folder: `imageSource: "file://" + path`.

## Keyboard (Passport)
- `shortcuts: [ Shortcut { key: "s"; onTriggered: ... } ]` on the page. They do not fire while a text field has the focus. [phone]
- Letters as in the system apps: S search, C new, T top, B bottom, N next, P previous, E edit, R refresh, Space play or pause.

## Active Frame
- `cover.qml` is a `MultiCover` with two `SceneCover`s: `MultiCover.level: CoverDetailLevel.High` (440x486 on the Passport) and
  `CoverDetailLevel.Medium` (440x195, with more than six open apps). [phone]
- It is a document of its own: create it in `main.cpp`, give it its own context properties, then `Application::setCover()`.
- Never show codes, passwords or documents on it.
