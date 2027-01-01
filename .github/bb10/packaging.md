# Package and build

## CI in two jobs
1. Compile in `ghcr.io/xiazy/blackberry10-toolchain` with `bb10-build --compile-only app` and `BB10_CONFIGURATION=Device-CMake`.
2. Package in `yamsergey/bb10-ndk` with `blackberry-nativepackager ... -devMode`, no network, no secrets.

The first image's own packager is version 1.4.2. It silently drops `entryPoint`, `invoke-target` and the theme, so an app packaged
with it has no background program and no Share entry. [phone] CI therefore reads `META-INF/MANIFEST.MF` and fails when the entry
point is missing. Do not remove that step. Images and actions stay pinned.

## bar-descriptor.xml
- `<platformVersion>10.3.0</platformVersion>` is required for entry points and invoke targets.
- `<id>` never changes: another id is another app, and the user's data stays behind in the old one.
- `<versionNumber>` has three parts and goes up with every build that leaves CI. The same version is not installed.
- Every program is an asset with `type="Qnx/Elf"`, the UI one also with `entry="true"`.
- `LD_LIBRARY_PATH` as in the other apps: `app/native/lib:/usr/lib/qt4/lib`.
- Permissions: ask for the fewest. The phone asks the user about each one at the first start, and they can be refused.
  Used in our apps: `access_internet`, `access_shared` (shared files), `use_camera`, `record_audio`, `post_notification`,
  `access_location_services`, `access_wifi_public`, `run_when_backgrounded`, `access_pimdomain_calendars`,
  `access_pimdomain_contacts`, `access_pimdomain_notebooks`, `access_sms_mms`. With `system="true"`: `run_native`, `_sys_run_headless`.
- The package is unsigned. It installs only on a rooted phone or one in Development Mode.

## Files in the package
- `app/assets/` is read-only on the phone (`asset:///`). Changing data goes to `QDir::homePath()`.
- Third-party code needs its licence file in the package.

## Installing
An agent never installs anything on a phone. A person decides when, plugs it in and types the password. Hand over the `.bar` and
short test steps: what to press and what should appear.
An update keeps the app's data; deleting the app deletes it.
