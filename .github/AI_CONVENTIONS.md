<!-- bb10-knowledge: start. Generated, do not edit here. -->
# BB10 rules for every change

Target: BlackBerry 10.3.3, Cascades (`bb.cascades 1.4`), Qt 4.8.6, 32-bit ARM. It is neither QtQuick nor Qt 5 nor Android.
Most mistakes below pass the compiler and fail only on the phone.

## Process
- Change only what the task asks. No reformatting, no renames, no edits in unrelated files.
- Do not invent APIs. If you cannot find a property, signal or class in this repository's code or in these notes, use one
  that is already used in the repository, or say that you are unsure.
- Copy the pattern of the nearest existing page or class before designing a new one.
- Never remove a workaround because it looks unnecessary. Comments that mention the phone describe real failures.
- The check (`bash .github/scripts/ai-check.sh`, where the repository has one) must pass. Then say "builds", not "works".
- Never edit anything under `.github/` unless the task names it.
- Never put keys, tokens, addresses or personal data in code, tests, logs or commit messages.

## Files
- QML lives only in `app/assets/`, file names in PascalCase. Load with `ComponentDefinition { source: "asset:///Name.qml" }`.
- C++ lives in `app/src/`. Add each new `.cpp` to `add_executable` and each header with `Q_OBJECT` to `qt4_wrap_cpp` in
  `app/CMakeLists.txt` (a repository with `app/build.sh` instead: read its header list).
- User-visible text: `qsTr()` in QML, `tr()` in C++, in English. If `app/translations/*.ts` exists, add the text there and
  never change existing source strings.
- Every new version: raise `versionNumber` in `bar-descriptor.xml` and add a section at the top of `Changelog.qml`, if present.

## C++
- No exceptions and no RTTI: no `throw`, `try`, `catch`, `dynamic_cast`, `typeid`.
- The standard library is C++03 (Dinkumware): no `<array>`, `<unordered_map>`, `<memory>` smart pointers, `<thread>`, `<regex>`,
  `std::to_string`, `std::move`. Use `QString`, `QList`, `QMap`, `QByteArray`, or `std::string` and `std::vector`.
- Write C++98 style: no lambdas, `auto`, range-for, `nullptr` or `override` in new code. Some of our apps compile with GCC 4.6.
- Qt 4 only. Not available: `QJsonDocument` (use `bb::data::JsonDataAccess`), `QUrlQuery` (use `QUrl::addQueryItem`),
  `QStringLiteral`, `QStandardPaths`, `connect(&A::x, ...)` (use `SIGNAL()` / `SLOT()`).
- Qt headers outside QtCore need the module: `#include <QtNetwork/QTcpSocket>`, `#include <QtGui/QImage>`.
- No global or static object with a destructor (link error `__dso_handle`): use a pointer or a function.
- `QString::toStdString()` is Latin-1 in Qt 4. Use `toUtf8().constData()` and `QString::fromUtf8()`.
- Network, files over a few KB, hashing: in a worker thread. Touch Cascades objects and `DataModel`s only in the UI thread;
  send results back with a queued signal.
- HTTPS: use the app's own client (`TlsHttp` or `Http`), never `QNetworkAccessManager` for a new server.
- Write files to `QDir::homePath()` (it already ends in `data`). `/accounts/1000/shared/...` needs `access_shared`.

## C++ and QML
- What QML must follow needs `Q_PROPERTY(... READ ... NOTIFY ...)`. A binding to a `Q_INVOKABLE` call runs once and never updates.
- 64-bit ids go to QML as strings. JavaScript numbers lose digits.
- QML numbers reach C++ as doubles. Convert before writing JSON that needs integers.

## QML
- One error in `main.qml` makes the app show a black screen or quit, without a message. An error in a page means it never opens.
- Property types: `int`, `real`, `double`, `bool`, `string`, `url`, `date`, `color`, `variant`, `alias`. No `var`, no `readonly`.
- JavaScript is ES5: `var` and `function` only. No `let`, `const`, arrow functions, template strings. Brace every `if`.
- No QtQuick items: `Rectangle`, `Item`, `Text`, `Image`, `MouseArea`, `Row`, `Column`, `Flickable`, `Repeater`, `Loader`, `anchors`.
  Use `Container`, `Label`, `ImageView`, `ScrollView`, `ListView`, `StackLayout`, `DockLayout`.
- No `Component.onCompleted`: it is `onCreationCompleted`. Cascades has no `Timer`; count time in C++.
- `Label`, `Container` and `ImageView` have no `onClicked`: `gestureHandlers: [ TapHandler { onTapped: { } } ]`.
- `SystemToast`, `SystemDialog`, `SystemPrompt`, `SystemListDialog` need `import bb.system 1.2` and go in `attachedObjects`.
- A property set from outside on a page made with `createObject()` must be declared in that page's file.
- A list row cannot see ids of the page. Put a function on the `ListView` and call `rowId.ListItem.view.fn(...)`.
- `DropDown`, `ToggleButton` and `Slider` send their "changed" signal also when code sets them. Compare with the current value
  first; seek or send only after a touch.
- `ActionItem` has no `visible`; it always needs an `imageSource`, or the phone shows a gear.
- Sizes in `ui.du(n)`, not pixels. Multi-line text needs `multiline: true`.

## More
Topics lie next to this file, in `topics/` or in `.github/bb10/`: qml, cpp, network, background, packaging, system, media, design,
security. Load the ones the task touches, not all. Something failed: `ERRORS.md`.

(bb10-knowledge ee2d25c)
<!-- bb10-knowledge: end -->

# This app
- Topic files for a task are in `.github/bb10/`.
