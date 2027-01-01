# C++ on BB10

## Two toolchains in our repositories
| Used for | Compiler | Image |
|---|---|---|
| Compiling almost every app (`bb10-build`, CMake) | Clang, C++11 language, C++03 library | `ghcr.io/xiazy/blackberry10-toolchain` |
| Packaging every app; compiling apps with `app/build.sh` | GCC 4.6.3, C++98 | `yamsergey/bb10-ndk:0.6` (SDK 10.3.1) |

Both images are pinned by digest in the workflows. Code written in C++98 style builds with both.
Two sets of names exist for the same C++ library: prefer `<string.h>` and `<stdlib.h>` to `<cstring>` and `<cstdlib>`.

## main.cpp
```cpp
Q_DECL_EXPORT int main(int argc, char **argv)
{
    QTextCodec::setCodecForCStrings(QTextCodec::codecForName("UTF-8"));
    QTextCodec::setCodecForTr(QTextCodec::codecForName("UTF-8"));
    bb::cascades::Application app(argc, argv);
    QCoreApplication::setOrganizationName("MyApp");   // QSettings uses both: never change them later
    QCoreApplication::setApplicationName("MyApp");
    Controller controller;
    QmlDocument *qml = QmlDocument::create("asset:///main.qml").parent(&app);
    qml->setContextProperty("_app", &controller);
    AbstractPane *root = qml->createRootObject<AbstractPane>();
    Application::instance()->setScene(root);
    return Application::exec();
}
```
- Context properties start with `_`, so they do not hide a property of a control.
- Connect `InvokeManager::invoked` before `exec()`, or a cold start from the Share menu is lost.
- Changing the organisation or application name, or the package id, loses the user's settings. [phone]

## Exposing data
```cpp
class Controller : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
public:
    Q_INVOKABLE void refresh();
Q_SIGNALS:
    void busyChanged();
    void itemsChanged();
};
```
- `QVariantList` of `QVariantMap` becomes an array of objects: `model.clear(); model.append(_app.items);`
- Forward declarations of `bb` classes need the nested form: `namespace bb { namespace system { class InvokeRequest; } }`, and
  signal and slot signatures the full name: `const bb::system::InvokeRequest &`.

## Threads
- `QtConcurrent::run()` with a `QFutureWatcher`, or a `QThread` subclass. In the destructor: ask it to stop, then `wait()`.
- A connection or name lookup cannot be interrupted. Do not block the UI thread to wait for it.
- Cancel flag: `volatile int` or `volatile bool`, checked once per block.

## Data
- JSON: `bb::data::JsonDataAccess json; QVariant v = json.loadFromBuffer(bytes);` then check `json.hasError()`. Link `bbdata`.
  Expect null, missing fields and numbers as `double` or `qlonglong`.
- Settings: `QSettings`, then `sync()` before another process reads them.
- Replace a file safely: write `name.tmp`, `fsync`, then POSIX `::rename()`. `QFile::rename()` does not overwrite, and deleting the
  old file first can lose both. [build]
- `QTextStream` needs `setCodec("UTF-8")`.
- Save when something changes and on `Application::thumbnail()`; the system may end a minimised app without a signal.

## Split for testing
Keep parsing, rules and formats in files without Cascades or `bb::` headers. Those compile on a PC with Qt 5 and are tested in
`.github/scripts/host-tests.sh`. This is the only automatic check of behaviour we have, so put the logic there.
