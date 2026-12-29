# CloudBerry

Native BlackBerry 10 (Cascades) cloud storage client. **MEGA first**; Dropbox and OneDrive may follow.

Status: **0.8.7 alpha** — sign in to MEGA (two-factor accounts too: the app asks for the 6-digit code), browse your Cloud Drive (and Rubbish bin), download files, upload files into a Cloud Drive folder (always as a new file; nothing is overwritten). Hold a file to copy a public link to it (anyone with the link can download it) or to turn its link off. Select several items (⋮ > Select, or long-press) to download, move or put them into the Rubbish bin; nothing is ever deleted permanently. Mark folders or files as *Always available* to keep copies on the phone; on a rooted phone they appear as a **MEGA** drive in the BB10 File Manager (registration method documented by [bb-fme](https://github.com/jbraddockm/bb-fme)), new files put into a marked folder there are uploaded, and edited files go up as a new MEGA version (if a file changed on both sides, both copies are kept). Files made on the phone that are not on MEGA yet show in the list marked "Only on the phone"; tap one to sync now. A file that was deleted or moved on MEGA is kept on the phone and marked so; tap it to upload it again. The list reloads when you come back to the app and after each background run. A background program (started by a system timer every 15–60 minutes, also when the app is closed) keeps these copies fresh and can upload new camera pictures to *Camera Uploads* on MEGA; files over 25 MB wait for the open app. Make a new folder from the ⋮ menu (Cloud Drive only); hold an item to rename it (not inside Always available folders). In the Rubbish bin, hold an item (or select several) and choose Restore to put it back where it was. The list can be sorted by name, newest first or largest first (⋮ menu). Downloads are decrypted on the phone and saved to `Downloads` (`/accounts/1000/shared/downloads`).

- **Works with the phone's own apps:** CloudBerry is in the *Share* menu of Pictures, the File Manager and others: pick it, open a folder and tap *Upload here*. A public link can go straight to BBM, e-mail or Remember (hold a file > *Share public link*), and a downloaded file opens in the phone's own viewer.
- **Keys:** T top, B bottom, U up one folder, C upload, R refresh, M the MEGA drive page. The Active Frame shows the running transfer and the last background sync.
- Talks to MEGA's public API (`g.api.mega.co.nz`) through a bundled Mbed TLS (TLS 1.2/1.3), because BB10's own TLS stack is too old for many servers. MEGA's client-side encryption (AES, PBKDF2, RSA session id) is implemented on top of Mbed TLS; it contains no MEGA SDK code.
- The password is only used to sign in and is never stored. The session id and the account's master key are kept in the app's private settings until you choose **Sign out**.
- MEGA may ask the phone for a proof of work (HTTP 402 hashcash) at sign-in; CloudBerry solves it, which can take a minute.
- A Log page (with Copy) helps report problems; it never contains the password, keys, session id or e-mail.
- Not supported yet: folders shared with you, links to folders.

<p>
  <img src="docs/screenshots/cloud-drive.png" width="360" alt="Folders of a MEGA Cloud Drive in CloudBerry">
</p>

Requires a rooted BlackBerry 10 phone with Development Mode to sideload the unsigned `.bar` from the CI artifact `cloudberry-dev-bar`.

Third-party: Mbed TLS (Apache-2.0, license bundled in the .bar), Mozilla CA root list (MPL-2.0).

License: MIT.
