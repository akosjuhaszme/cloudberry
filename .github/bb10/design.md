# Design rules of our apps

Guidelines of the platform: `bb10-knowledge: upstream/bb10-skills/skills/bb10-ux/`.

## Where an action goes
| Place | What belongs there |
|---|---|
| Action bar and ⋮ | Only what can be done with the screen in view. The main action is the round Signature button |
| Holding an item | Only actions for that item. One row type per kind, no greyed entries |
| Swipe down | Settings, About, and tools for the whole app (backup, lock). Never the log |
| Settings | Sign-in, tokens, intervals, background test. "Open the log" at the bottom |
| On the page | States the user switches, and what applies only for a while (Move here, Cancel) |

- Nothing is in two places. Several equal areas are tabs.
- Sign out and every delete ask first, or offer Undo.
- A button that cannot work now says why when pressed. A grey entry without a reason was read as a fault.

## Icons
- Every `ActionItem` has an `imageSource`. Without it the phone shows a gear, and the gear stands for Settings only. Not needed for
  title bar actions, `DeleteActionItem`, `MultiSelectActionItem` and share items.
- White PNG, 81x81, transparent background. The phone tints it. A dark icon comes out almost black.

## Wording
- The apps are in English, in plain words. Say what happens: "Back up tasks and notes", not "Save a copy of Remember".
- An error says what the user can do. Setup must not look like a broken app to a stranger.
- Times and dates in the phone's own time zone.
- Show progress for everything over a second, and the result at the end: "3 files uploaded".

## Simplicity
- Few settings with good defaults. Mobile data and automatic deletes are off at first.
- Sync services let the user choose "everything, new items too" or "only selected".
- Nothing may need a server of our own, a paid service or a computer, if it can be avoided.

## About, Help, Changelog, Feedback
- The About page has these three tabs and a support link. New features and keys also go into Help.
- Every version gets a section at the top of `Changelog.qml`, in the user's words.
- Feedback opens the phone's mail app with the version filled in. The log is attached only if the user switches it on, after
  `LogScrub` removed personal data.
