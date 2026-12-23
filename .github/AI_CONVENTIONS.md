# Rules for AI-generated changes (Aider/Gemini, Copilot)

These rules come from real mistakes in earlier AI drafts.

## BB10 Cascades app rules (Qt 4.8, bb.cascades 1.4)

These are checked by the build in `.github/scripts/ai-check.sh`, or are known runtime failures. Follow them exactly.

### Files and locations
- QML files live ONLY in `app/assets/`. Never create `.qml` files in the repo root or other folders.
- Load other QML pages with `ComponentDefinition { source: "asset:///PageName.qml" }` (always the `asset:///` prefix). Page file names are PascalCase, e.g. `PhotoViewPage.qml`.
- New C++ files go in `app/src/` and must be added to `app/CMakeLists.txt` (the CI builds with CMake, `BB10_CONFIGURATION=Device-CMake`).
- New user-visible strings: wrap in `qsTr()` in QML / `tr()` in C++ (English UI for now).

### C++ (app/)
- Toolchain: Qt 4.8.6 + Cascades, compiled with `-fno-exceptions -fno-rtti` and the old Dinkumware C++03 library. No `throw`/`try`/`catch`, no `dynamic_cast`, no `std::array`, `std::to_string`, `<unordered_map>`, `<memory>` smart pointers, `nullptr` is fine but prefer `0` in Qt-style code.
- Qt 4 only: no Qt 5 APIs (`QUrlQuery`, `QJsonDocument`, `QStringLiteral`, new-style `connect(&A::sig, ...)` with lambdas, `QUrl::query()` overloads from Qt 5). Use `SIGNAL()`/`SLOT()` connects, `bb::data::JsonDataAccess` for JSON.
- Anything QML must REACT to must be a `Q_PROPERTY(... READ ... NOTIFY xChanged)`. QML bindings to `Q_INVOKABLE` function calls (e.g. `visible: _cards.viewMode() == "grid"`) are evaluated ONCE and never update. Add a property + NOTIFY signal instead.
- Persist small settings with `QSettings`. Files the app writes go under `QDir::homePath()` (the sandbox `data/` folder).

### QML (Cascades is NOT QtQuick)
- A single QML error in main.qml means the root object is never created: the phone shows a black screen and the app does not exit. `.github/scripts/qml-lint.sh` (run by the build) catches the known cases below.
- Property types in Qt 4.8 QML: `int`, `real`, `double`, `bool`, `string`, `url`, `date`, `color`, `variant`, `alias` or an object type. NO `var`, `int64`, `qint64`, `long`, `float`. Use `variant` for 64-bit ids coming from C++.
- `Label` has NO `onLinkActivated`. For HTML links use `content.flags: TextContentFlag.ActiveText`; the system opens them itself.
- `SystemPrompt.inputField.inputMode` takes `SystemUiInputMode`, never `TextFieldInputMode` (that one is only for `TextField.input`). When unsure, leave it out.
- Setting a property from JavaScript on a page created with `createObject()` (e.g. `page.openedAt = ...`) needs that property DECLARED in the page's QML file (`property variant openedAt: 0`). Otherwise Qt 4.8 throws, the rest of the handler is skipped and the page never opens.
- No QtQuick elements or features: `Rectangle`, `Text`, `Item`, `MouseArea`, `Row`, `Column`, `Loader`, `anchors.*`, `import QtQuick`.
- `ImageView`, `Container`, `Label` have NO `onClicked`. Use `gestureHandlers: [ TapHandler { onTapped: { ... } } ]`.
- Only `Button`, `ActionItem`, `ListView` items (via `onTriggered` on the ListView) etc. have click/trigger signals. Check the API reference before using a signal: https://developer.blackberry.com/native/reference/cascades/ (archived: web.archive.org).
- `ListView` layouts: `StackListLayout` or `GridListLayout` (`columnCount`). Switch the layout from C++-backed properties, not by comparing `layout` objects or indexing `attachedObjects` from list items.
- Inside `ListItemComponent`, reach outside objects via `ListItem.view` and functions defined on the ListView; ids outside the component are not visible.
- Pushing pages: `var page = def.createObject(); navigationPane.push(page);` Pop with `navigationPane.pop()`. Use the existing NavigationPane id / pattern of the file you edit.
- Images from the sandbox: `imageSource: "file://" + absolutePath`.
- Dialogs: `SystemListDialog`, `SystemToast`, `SystemDialog` from `bb.system` (import `bb.system 1.2`).

### Process
- Keep the change small and focused on the issue. Do not reformat or touch unrelated files.
- Do not invent APIs. If unsure an API exists in BB10 10.3 / Qt 4.8, choose a simpler approach that certainly exists.
- The build check (`bash .github/scripts/ai-check.sh`) must pass before you finish.
