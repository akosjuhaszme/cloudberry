# Giving a task to a free model, and checking the result

From about forty merged changes that Gemini and other free models wrote for our apps through the `aider-gemini` workflow.

## The brief
1. One small step per issue, one or two files. Split a feature: helper with tests, then the C++ class, then the QML.
   Big issues ended with no change at all.
2. Name every file to edit by its full path (`app/src/Player.cpp`). The workflow puts named files into the chat; a model that has to ask
   for a file often edits nothing.
3. Name the topic files the task needs, for example `.github/bb10/qml.md`. The workflow loads them read-only.
   One or two are enough, four is the limit.
4. Give exact API facts: the property, the signature, the JSON of a real answer. Models invent column names, fields and properties.
   A short code sample of the call is worth more than a paragraph.
5. Say what must not change, and how a person will test it.
6. Notes for a second try go into the issue text, then put the label on again.

Large files (over about 600 lines) and vendored code must stay out of the chat, they use up the free limit per minute: `.aiderignore`.

### Template
```
Goal: one sentence, what the user sees.
Files: app/assets/SettingsPage.qml, app/src/Player.h, app/src/Player.cpp
Read: .github/bb10/qml.md
Steps:
1. ...
Facts: (signature, JSON sample, existing function to copy)
Do not: change other pages, edit existing text in the .ts file.
Test on the phone: open Settings, switch X on, ...
```

## The review
- Compare the diff with the brief, file by file. Typical faults:
  - `.ts` files: source texts rewritten instead of added
  - a QML property or `attachedObjects` given twice on one object: the page never opens
  - `int` where the value is 64-bit; missing check for null or an empty list
  - an invented property; `onClicked` on a `Label`; QtQuick types
  - a new `.cpp` or `Q_OBJECT` header missing in `CMakeLists.txt`
  - build output or the tool's own files committed
- A green check covers syntax, host tests and compiling. It does not open a single page. Read all QML line by line.
- A formula, parser or encoder: compare with an independent implementation.
- Free tiers may use what they are sent. Only send repositories that may become public.

## Who does what
| Work | Who |
|---|---|
| A small, well described change in one or two files | Free model |
| Parsers and rules with host tests | Free model, the tests tell |
| Background programs, crypto, sync, data migration, packaging | Claude or a person: the failures show only on the phone |
| Merging and installing | Never the free model |
