---
name: bb10-knowledge
description: Rules, tested patterns and error fixes for native BlackBerry 10 apps (Cascades QML, Qt 4.8, C++03, .bar packages). Use when writing, reviewing, building or debugging BB10 code, for example bb.cascades QML, bar-descriptor.xml, headless background programs, or an app that builds but fails on the phone.
license: MIT
---
# BlackBerry 10 native apps

Paths are relative to the root of the repository. BB10 is neither QtQuick nor Qt 5 nor Android, and most mistakes pass the compiler and fail only on the phone.

1. Read `.github/AI_CONVENTIONS.md` first. It applies to every change.
2. Read only the topics that the task touches:

| File | Read it for |
|---|---|
| `.github/bb10/qml.md` | Pages, lists, settings, dialogs, Active Frame, keyboard |
| `.github/bb10/cpp.md` | Compilers, Qt 4, C++ and QML together, threads, settings, JSON |
| `.github/bb10/network.md` | HTTPS, downloads, certificates, connections that die |
| `.github/bb10/background.md` | Work while the app is closed, notifications, battery |
| `.github/bb10/packaging.md` | `bar-descriptor.xml`, the CI build, versions, installs |
| `.github/bb10/system.md` | Share menu, other apps, files, File Manager, Remember, calendar, contacts |
| `.github/bb10/media.md` | Camera, barcodes, playback, microphone |
| `.github/bb10/design.md` | Where menu items go, icons, wording, About and feedback pages |
| `.github/bb10/security.md` | PINs, encryption, secrets, logs |
| `.github/bb10/delegation.md` | Writing a task for a free model; reviewing the result |

3. Something fails: look up the symptom or the compiler message in `.github/bb10/ERRORS.md`.
4. After a QML change run the lint from the root of the app's repository: `.github/scripts/qml-lint.sh`, if the repository has it.

Statements are tagged: [phone] seen on a real phone, [build] shown by a compiler or test, [upstream] and [guess] unproven.
A green build never proves that QML works: say "builds", not "works", until someone saw it on a phone.
