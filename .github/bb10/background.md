# Work while the app is closed

Code: `bb10-knowledge: snippets/background/`. Longer story: `bb10-knowledge: upstream/bb10-skills/docs/09-headless-service.md`.

## The recipe that works [phone]
1. A second small program (`name-headless`) in the same package: its own `main()` with `bb::Application`, no window, no Cascades.
2. `bar-descriptor.xml`: a second asset with its own `entryPointId`, an `<entryPoint>` of type `Qnx/Elf` with a memory class, an
   `<invoke-target>` of type `application.headless` with the filter `bb.action.system.TIMER_FIRED`, and the permission
   `_sys_run_headless`. See `bb10-knowledge: snippets/background/bar-descriptor.xml`.
3. The app registers a recurring timer with `InvokeManager::registerTimer()`. The shortest interval is 6 minutes.
4. The timer starts the program, it does its work in seconds, writes the result to `QSettings`, and quits.

The app must be opened once after every install, so that it registers the timer.

## Traps
- Register about 3 s after the start. Only an app in the foreground may register. [phone]
- An existing id is refused (error 2): deregister first, wait a second, then register. [phone]
- Without a memory class the program gets 3 MB. `_sys_headless_xlarge` gives 30 MB. Log the limit at every run
  (`bb10-knowledge: snippets/background/MemoryLimit.h`).
- The packager of the compile image drops all this silently. See packaging.md. [phone]
- **The phone pauses the program while it sleeps**, sometimes until the next timer. Then a wall-clock limit ends it at once and two
  runs are lost. Count running time with a 2 s tick; a gap over 30 s is a pause: cancel, then start the work again. [phone]
- Two runs can overlap, and the app itself may be syncing: take a lock file with a time in it, and check that it is still yours.
- A background program cannot open the app or another app. Give the `InvokeRequest` to the notification instead.
- End with `_exit()` if a connection hangs at the limit; a worker thread stuck in a lookup cannot be joined.
- Hand settings over and log what the program read. In one app it saw empty settings. [phone]
- Resident programs (`_sys_headless_nostop`) start and stay. An update of the app does not end the old one. [phone]

## Battery
- Every 30 to 60 minutes at most, every few hours if the user would not notice. Offer "Off".
- Count the interval from midnight, so that all our apps wake the phone at the same moment.
- Never try more often after a refusal.

## Notifications
```cpp
bb::platform::Notification *n = new bb::platform::Notification(this);
n->setTitle(title);
n->setBody(body);
n->setInvokeRequest(open);   // a tap in the Hub opens the app
n->notify();
```
Permission `post_notification`, library `bbplatform`. One per subject, not one per item. The first run after a subscription
reports nothing. Settings show "Last background check" and a test button: without them nobody can tell whether it runs.
An own Hub tab, rows and cards: `bb10-knowledge: upstream/bb10-hub-integration/`.
