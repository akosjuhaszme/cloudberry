# PINs, secrets, logs

## Encryption at rest
Use `PinVault` from AuthBerry unchanged; do not write crypto of your own.
- A random 256-bit key encrypts the data with AES-256-GCM. The PIN wraps only that key (PBKDF2-HMAC-SHA256, the number of rounds
  measured on the phone). Changing the PIN leaves the data files alone.
- Key derivation takes about a second: worker thread. Wrong PINs: wait 30 s, doubling to an hour.
- Wipe keys from memory on lock. Lock a set time after the app was minimised.
- A short PIN can be tried out on a copied file. Say so in the README.
- A backup has its own password (10 characters or more) and restores by adding, never by replacing.

## Migrating data
Write the new file, read it back, compare every record, and only then delete the old one. Log the counts.

## Secrets
- Tokens typed by the user stay in the app's own folder, file mode 0600. Never in `shared`, in a log or in a test.
- Keys for free services come from a CI secret at build time.
- Copied codes leave the clipboard after 60 s.

## Logs
- Names, titles, file names and places from the user's data go in `"quotes"`: `LogScrub` removes quoted text, addresses, links and
  paths before a log is sent. SyncBerry also has a list of safe line heads; add new technical lines there.
- No coordinates, no tokens, no message texts. Counts and lengths are enough to find a fault.
- Every app has a log page with a Copy button, newest line first, and writes its version at the start.
