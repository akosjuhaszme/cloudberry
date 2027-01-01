# CloudBerry

Native BlackBerry 10 (Cascades) cloud storage client for **MEGA**, and since 0.9.0 **Dropbox** and **iCloud Drive** (browse and download only, not yet tried on a phone).

Status: **0.14.0 alpha**. MEGA: sign in to MEGA (two-factor accounts too: the app asks for the 6-digit code), browse your Cloud Drive (and Rubbish bin), download files, upload files into a Cloud Drive folder (always as a new file; nothing is overwritten). Hold a file to copy a public link to it (anyone with the link can download it) or to turn its link off. Select several items (⋮ > Select, or long-press) to download, move or put them into the Rubbish bin; nothing is ever deleted permanently. Mark folders or files as *Always available* to keep copies on the phone; on a rooted phone they appear as **MEGA offline** in the BB10 File Manager (registration method documented by [bb-fme](https://github.com/jbraddockm/bb-fme)), new files put into a marked folder there are uploaded, and edited files go up as a new MEGA version (if a file changed on both sides, both copies are kept). Files made on the phone that are not on MEGA yet show in the list marked "Only on the phone"; tap one to sync now. A file that was deleted or moved on MEGA is kept on the phone and marked so; tap it to upload it again. The list reloads when you come back to the app and after each background run. A background program (started by a system timer every 15–60 minutes, also when the app is closed) keeps these copies fresh and can upload new camera pictures to *Camera Uploads* on MEGA; files over 25 MB wait for the open app. Make a new folder from the ⋮ menu (Cloud Drive only); hold an item to rename it (not inside Always available folders). In the Rubbish bin, hold an item (or select several) and choose Restore to put it back where it was. The list can be sorted by name, newest first or largest first (⋮ menu). Downloads are decrypted on the phone and saved to `Downloads` (`/accounts/1000/shared/downloads`).

- **Works with the phone's own apps:** CloudBerry is in the *Share* menu of Pictures, the File Manager and others: pick it, open a folder and tap *Upload here*. A public link can go straight to BBM, e-mail or Remember (hold a file > *Share public link*), and a downloaded file opens in the phone's own viewer.
- **After a restart of the phone** the File Manager forgets the clouds; CloudBerry puts them back when it is opened or at its next background run (since 0.10.0).
- **Where things are:** the tab button (bottom left) switches between MEGA, Dropbox and iCloud Drive. The bottom bar and its ⋮ menu hold what you can do with the open folder, holding an item shows what you can do with that item, and the app menu (swipe down from the top) has Settings, Phone backup and About. The *MEGA drive* page (always available files, camera upload, background sync) and the log are in Settings.
- **Keys:** T top, B bottom, U up one folder, C upload, R refresh, M the File Manager page. The Active Frame shows the running transfer and the last background sync.
- Talks to MEGA's public API (`g.api.mega.co.nz`) through a bundled Mbed TLS (TLS 1.2/1.3), because BB10's own TLS stack is too old for many servers. MEGA's client-side encryption (AES, PBKDF2, RSA session id) is implemented on top of Mbed TLS; it contains no MEGA SDK code.
- The password is only used to sign in and is never stored. The session id and the account's master key are kept in the app's private settings until you choose **Sign out**.
- MEGA may ask the phone for a proof of work (HTTP 402 hashcash) at sign-in; CloudBerry solves it, which can take a minute.
- A Log page (Settings > Open the log, with Copy) helps report problems; it never contains the password, keys, session id or e-mail.
- Not supported yet on MEGA: folders shared with you, links to folders.

## Everything in the File Manager

*Show in the File Manager* on the Dropbox or iCloud Drive tab (or Settings > File Manager and camera upload > *Show the clouds in the File Manager*) lists each signed-in cloud as an entry of its own below the media card: **Dropbox**, **iCloud**, **MEGA**. Nothing is copied beforehand: a folder is listed when you open it, a file is downloaded when you tap it. Until 0.11.0 they were folders of one entry, CloudBerry-Online.

The *Always available* copies have their own entry, **MEGA offline**, because BlackBerry's WebDAV client shows nothing at all without a network. They stay where they were (`misc/MEGA`), and edits and new files there are still uploaded.

- Read-only for now: saving, renaming and deleting there are refused. For copies that sync both ways use *Always available* (MEGA).
- Needs root (to register the entries) and an internet connection. The File Manager's own WebDAV client keeps a copy of each file you open; switching them off removes those copies.
- A small background service answers the File Manager on `127.0.0.1` only, with a random password. It sleeps while nobody asks. After a restart of the phone it comes back within half an hour, or at once when you open CloudBerry.
- One download at a time; other requests wait for it. Documents that are folders inside (some iCloud `.pages`) can only be downloaded in the app.
- The method comes from [Tendrive](https://github.com/zsavajji/tendrive) (MIT), which found out how BlackBerry's WebDAV client works.

## Phone backup

App menu (swipe down from the top) > *Phone backup* saves the phone's contacts (one `.vcf` file) and text messages (one `.xml` file) into `Documents/CloudBerry backup`, and uploads them to the folder *Phone backup* on MEGA if you ask for it. It only reads: nothing on the phone is changed. Not yet tried on a phone.

- The files are not encrypted on the phone; MEGA encrypts them when they are uploaded.
- Contacts come back by opening the `.vcf` file. Text messages cannot be put back on BlackBerry 10; the `.xml` file follows the format of the Android app *SMS Backup & Restore* (import not tried yet). Pictures in messages are not saved.
- It asks for the permissions *Contacts* and *Text Messages*. Everything else in CloudBerry works without them.

## Dropbox and iCloud Drive

Open them from the tab button at the left end of the bottom bar. Browse, tap a file to download it, or select several. CloudBerry changes nothing there: no upload, move or delete.

- **Dropbox** uses the official API and asks for read access only. Tap *Sign in to Dropbox* and scan the code with another phone on the same Wi-Fi: a page served by the BlackBerry itself leads to Dropbox and takes the long code, so nothing has to be typed. Without a second phone, open Dropbox in the phone's own browser and copy the code: CloudBerry takes it from the clipboard. Typing it works too. Dropbox never gives CloudBerry your password. *Sign out* also ends the access at Dropbox.
- **iCloud Drive** has no official interface, so CloudBerry signs in the way icloud.com does; Apple can change this at any time. The password is only used to prove to Apple that you know it (SRP) and is never stored. Apple asks for the six-digit code from one of your devices, or sends a text message. The session ends after a while, then you sign in again. It does not work with Advanced Data Protection, security keys or accounts kept in mainland China.
- The sessions are kept in files that only the app can read, until you sign out.
- **Building it yourself:** make a free app at [dropbox.com/developers](https://www.dropbox.com/developers/apps) (scoped access, `files.metadata.read` and `files.content.read`) and set its *App key* as the Actions secret `DROPBOX_APP_KEY`. Without it the app asks for a key.
- Host tests with fake servers: `.github/scripts/host-tests.sh`.

<p>
  <img src="docs/screenshots/cloud-drive.png" width="360" alt="Folders of a MEGA Cloud Drive in CloudBerry">
</p>

Requires a rooted BlackBerry 10 phone with Development Mode to sideload the unsigned `.bar` from the CI artifact `cloudberry-dev-bar`.

Third-party: Mbed TLS (Apache-2.0, license bundled in the .bar), Mozilla CA root list (MPL-2.0), [QR Code generator](https://www.nayuki.io/page/qr-code-generator-library) (MIT), parts of [Tendrive](https://github.com/zsavajji/tendrive) (MIT, `third_party/tendrive/LICENSE`). The iCloud protocol facts come from [pyicloud](https://github.com/timlaing/pyicloud) (MIT).

Unofficial: not affiliated with MEGA, Dropbox or Apple.

License: MIT.

## Feedback

Swipe down from the top > *About* > *Bug report / feedback* is a short form that opens the phone's mail composer with your text and the app and phone version filled in. The app's log goes in only if you tick it, with names and links hidden, and nothing is sent until you press Send. You can also use the [form on GitHub](https://github.com/akosjuhaszme/cloudberry/issues/new/choose).
