# The phone's own functions and other apps

## Receive files and text from the Share menu [phone]
An `<invoke-target>` of type `application` with the UI entry point, and filters:
```xml
<filter>
    <action>bb.action.SHARE</action>
    <mime-type>*</mime-type>
    <property var="uris" value="file://"/>
    <property var="exts" value="mp3,m4b"/>   <!-- optional -->
</filter>
```
| To accept | mime-type | uris |
|---|---|---|
| One file | `*` or `audio/*` | `file://` |
| Several files | `filelist/*` | `list://` (the data is a JSON list with `uri`) [build] |
| Text | `text/plain` | `data://local` |
| A link from the browser | `*` | `http://,https://` (the address is in `request.uri()`) [build] |

Read it in a slot on `bb::system::InvokeManager::invoked`. Example: `bb10-knowledge: snippets/Importer.cpp`. Shared files must be copied, and
`file://` addresses are percent-encoded.

## Send
- Share out of QML: `InvokeActionItem { query { mimeType: "text/plain"; invokeActionId: "bb.action.SHARE" } }`.
- Open a web page: target `sys.browser`, action `bb.action.OPEN`, the uri.
- Write an e-mail: target `sys.pim.uib.email.hybridcomposer`, action `bb.action.SENDEMAIL`, a `mailto:` uri with subject and body. [phone]
- A reminder in Calendar: write an `.ics` file and open it with `bb.action.OPEN` and `text/calendar`. [phone]
- Addresses in Contacts and Calendar always open BlackBerry Maps. No other app can take them over.

## Files
| Folder | Path |
|---|---|
| The app's own | `QDir::homePath()` |
| Documents, downloads, music | `/accounts/1000/shared/documents`, `/downloads`, `/music` |
| Camera pictures | `/accounts/1000/shared/camera` |

Let the user choose with `FilePicker` (`bb.cascades.pickers 1.0`, library `bbcascadespickers`).
An entry in the File Manager (a local folder or a WebDAV service of our own) needs root: the CloudBerry app does it.

## Remember (tasks and notes), `bb::pim::notebook`, library `bbpim`
- The **folder** decides whether an entry is a task or a note. Folders made by an app hold tasks; for notes use the built-in one. [phone]
- Moving an entry gives it a new id, and freed ids are used again. Never trust a stored id without comparing the title. [phone]
- Entries edited on the phone are HTML.
- Tags cannot be read or written through the public API. We write `#tag` in the last line of the text.
- CalDAV accounts do not bring tasks into Remember.

## Location
GPS often finds nothing indoors. Show the last known place, allow several minutes outdoors, and say what is happening. [phone]
