# Something failed: symptom, cause, fix

## On the phone
| Symptom | Cause | Fix |
|---|---|---|
| Black screen, or the app quits at the start | An error in `main.qml`: unknown type or property, missing import | Run the lint; log `QmlDocument::errors()`; undo the last QML change [phone] |
| A page does not open when its button is pressed | An error in that page's QML, or a property set on it that it does not declare | Declare `property variant x`; check the file's imports [phone] |
| Accented letters come out garbled | Qt 4 reads C strings as Latin-1 | `QTextCodec::setCodecForCStrings` and `setCodecForTr` with UTF-8, first lines of `main()` [phone] |
| A value on the screen never changes | The binding calls a `Q_INVOKABLE` | `Q_PROPERTY` with `NOTIFY` |
| The player jumps to 0 when a page opens | A `Slider` sends `valueChanged` when code sets it | Seek only after a touch on it [phone] |
| A menu entry shows a gear | The `ActionItem` has no `imageSource` | White 81x81 PNG [phone] |
| The Active Frame is empty | A single `SceneCover` was empty on a Passport | `MultiCover` with a High and a Medium cover [phone] |
| "SSL handshake failed" (Qt error 6) | Qt's network stack and many current servers do not agree | The bundled Mbed TLS client [phone] |
| A request hangs until the timeout although the answer came | The server keeps the connection open despite `Connection: close` | Stop at `Content-Length` or the last chunk [phone] |
| The background program never runs | The old packager dropped its entry point without a word | Package with the 10.3.1 SDK, `platformVersion` 10.3.0 [phone] |
| Timer refused, error 2 | No such headless target in the package, the id is already registered, or the caller is in the background | Check the manifest; deregister first; register 3 s after the start [phone] |
| Background work is lost at night | The phone pauses the program; a wall-clock limit then ends it | Count running time only, start again after a pause [phone] |
| A background program reads empty settings | Not proven; `QSettings` with explicit names read nothing in one app | Hand the values over in a plain file, log what was read [phone] |
| After an update the old background service still runs | An update does not end a resident (`nostop`) program | Compare builds at the start and end the old one [guess] |
| An API does nothing and gives no error | A permission is missing in `bar-descriptor.xml` | Add it; the user may also have refused it |
| The list is not offered in the Share menu | The invoke filter does not match the type or uri | See topics/system.md |
| A new build changes nothing | The version is the same, so the installer kept the old app | Raise the version [upstream] |
| The update fails with "navigator service failed" and the app no longer starts | Not known | Restart the phone, switch Development Mode on again, install over the old app; data stays [phone] |
| The phone is not found over USB | Development Mode goes off with every restart | Switch it off and on [phone] |

## In the build
| Message | Cause | Fix |
|---|---|---|
| `undefined reference to ... staticMetaObject` or `vtable for X` | The header is not in `qt4_wrap_cpp` | Add it |
| `undefined reference to` one of our functions | The `.cpp` is not in `add_executable` | Add it |
| `__dso_handle` | A global object with a destructor | Make it a pointer or a function |
| `QImage: No such file`, `QNetworkReply: No such file` | Qt 4 needs the module folder | `#include <QtGui/QImage>` |
| `cannot use 'throw' with exceptions disabled` | No exceptions here | Return a result struct with an error text |
| `no member named 'to_string' in namespace 'std'` | C++03 library | `QString::number()` or `snprintf` |
| `INT64_MIN` or `PRId64` undeclared | Old C library macros | `#define __STDC_LIMIT_MACROS` or `__STDC_FORMAT_MACROS` before the first include |
| The packager refuses `platformVersion` 10.3.0 | The toolchain's packager is version 1.4.2 (PlayBook) | Compile only there; package with the 10.3.1 SDK |
