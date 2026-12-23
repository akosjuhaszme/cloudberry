#!/usr/bin/env bash
# Catch QtQuick / Qt 5 QML that Cascades (Qt 4.8, bb.cascades 1.4) cannot load.
# One such line makes main.qml fail to create its root object: the app then shows
# only a black screen on the phone and never exits. Run from the repo root.
set -u
files=$(find . -name '*.qml' -not -path './.git/*' -not -path '*/build/*' | sort)
[ -z "$files" ] && { echo "ok (no QML)"; exit 0; }
fail=0
check() {  # check <regex> <message>
  hits=$(grep -nE "$1" $files 2>/dev/null || true)
  if [ -n "$hits" ]; then
    echo "ERROR: $2"; echo "$hits"; fail=1
  fi
}
check '^\s*import\s+Qt(Quick|\.labs)' 'QtQuick imports do not exist on BB10. Use bb.cascades 1.4.'
check '\bproperty\s+(var|int64|qint64|quint64|long|float)\b' 'Unknown QML property type in Qt 4.8. Use int, real, bool, string, url, date or variant.'
check '\bonLinkActivated\s*:' 'Cascades Label has no onLinkActivated. Use content.flags: TextContentFlag.ActiveText (links open by themselves).'
check '^\s*(MouseArea|Rectangle|Text|Row|Column|Item|Flickable|Repeater|Loader)\s*\{' 'QtQuick element. Cascades uses Container, Label, ImageView, ScrollView, ComponentDefinition.'
check '\banchors\.' 'Cascades has no anchors. Use layouts (StackLayout, DockLayout) and alignment.'
check 'inputField\.inputMode\s*:\s*TextFieldInputMode' 'SystemPrompt inputField takes SystemUiInputMode, not TextFieldInputMode.'
# SystemToast/SystemDialog/SystemPrompt/... live in bb.system: without the import the page cannot be created.
for f in $files; do
  if grep -qE '^\s*System(Toast|Dialog|Prompt|ListDialog|CredentialsPrompt|ProgressDialog|ProgressToast)\s*\{' "$f" && ! grep -qE '^\s*import\s+bb\.system\b' "$f"; then
    echo "ERROR: $f uses a bb.system element (SystemToast, SystemDialog, ...) but does not import bb.system."; fail=1
  fi
done
[ "$fail" -eq 0 ] && echo "ok"
exit "$fail"
