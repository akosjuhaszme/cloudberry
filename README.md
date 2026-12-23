# CloudBerry

Native BlackBerry 10 (Cascades) cloud storage client. **MEGA first**; Dropbox and OneDrive may follow.

Status: **0.1.0 alpha, read-only** — sign in to MEGA, browse your Cloud Drive (and Rubbish bin), download files. Downloads are decrypted on the phone and saved to `Downloads` (`/accounts/1000/shared/downloads`).

- Talks to MEGA's public API (`g.api.mega.co.nz`) through a bundled Mbed TLS (TLS 1.2/1.3), because BB10's own TLS stack is too old for many servers. MEGA's client-side encryption (AES, PBKDF2, RSA session id) is implemented on top of Mbed TLS; it contains no MEGA SDK code.
- The password is only used to sign in and is never stored. The session id and the account's master key are kept in the app's private settings until you choose **Sign out**.
- Not supported yet: accounts with two-factor authentication, uploads, folders shared with you, public links.

Requires a rooted BlackBerry 10 phone with Development Mode to sideload the unsigned `.bar` from the CI artifact `cloudberry-dev-bar`.

Third-party: Mbed TLS (Apache-2.0, license bundled in the .bar), Mozilla CA root list (MPL-2.0).

License: MIT.
