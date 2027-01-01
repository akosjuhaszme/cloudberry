# Camera, barcodes, sound

## Camera and barcode scanner [phone]
Full page: `bb10-knowledge: snippets/ScanPage.qml` (from a BlackBerry sample, Apache-2.0).
- `Camera` with a `BarcodeDetector` in `attachedObjects`, `import bb.cascades.multimedia 1.0`, library `bbcascadesmultimedia`,
  permission `use_camera`.
- Order: `open(CameraUnit.Rear)`, then in `onCameraOpened` the settings and `startViewfinder()`. Close with `stopViewfinder()`, `close()`.
- **Close the camera when the app is minimised, the screen goes off or the page is popped**, and open it again on return. One app
  kept it open and used 3 to 4 % CPU all day. The camera may still be opening when that happens: remember the wish in a property
  and check it in `onCameraOpened`.
- `detected` fires many times. Take the first and set a flag.
- Upstream saw a hint disappear under the viewfinder. Our scan page draws its hint over it, as BlackBerry's sample does; nobody
  reported on it. Put nothing there that the user cannot do without.
- Photos come with an EXIF rotation. Turn them before saving a copy.

## Drawing a barcode
Draw whole pixels per bar in C++ (`bb::ImageData`), show it with `scalingMethod: ScalingMethod.AspectFit` on white with a quiet zone.
Test the encoder against an independent decoder (zbar) on a PC. A wrong parity table looked perfect to the eye.

## Playing sound
- `bb::multimedia::MediaPlayer`, library `bbmultimedia`. Going on while minimised or locked: `run_when_backgrounded`. [phone]
- Keys and the lock screen: `NowPlayingConnection`.
- Save the position every few seconds, not only at the end.
- Long files (150 MB, several hours) play and resume. [phone]

## Recording [phone]
With `libasound` (`snd_pcm_plugin_*`), call **`snd_pcm_plugin_set_disable(handle, PLUGIN_MMAP)` before `snd_pcm_plugin_params`**.
Without it 38 % of the recorded sound was stale copies from 0.34 s earlier. Permission `record_audio`.

## Heavy computing
The Passport has four cores. Speech recognition ran at about real time with four threads, 1.7 times slower with one. ARM code needs
`-mfpu=neon`. Measure on the phone; a PC says nothing about it.
