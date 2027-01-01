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
check '\breadonly\s+property\b' 'Qt 4.8 refuses readonly properties. Use a plain property.'
check '\bComponent\.(onCompleted|onDestruction)\b' 'Cascades has no Component.onCompleted. Use onCreationCompleted.'
check '^\s*(let|const)\s+[A-Za-z_]' 'JavaScript is ES5 here. Use var.'
check '=>\s*(\{|[A-Za-z_(])' 'No arrow functions in ES5. Use function () { }.'
check '^\s*Timer\s*\{' 'Cascades has no Timer element. Count time in C++ (QTimer).'
check '^\s*(enabled|visible|text|title)\s*:.*\.count\(\)' 'A binding is not updated when count() changes. Keep it in a property.'
# SystemToast/SystemDialog/SystemPrompt/... live in bb.system: without the import the page cannot be created.
for f in $files; do
  if grep -qE '^\s*System(Toast|Dialog|Prompt|ListDialog|CredentialsPrompt|ProgressDialog|ProgressToast)\s*\{' "$f" && ! grep -qE '^\s*import\s+bb\.system\b' "$f"; then
    echo "ERROR: $f uses a bb.system element (SystemToast, SystemDialog, ...) but does not import bb.system."; fail=1
  fi
done
# One property given twice in the same object: the page cannot be created.
twice=$(awk '
  FNR==1 { level=0; split("", first) }
  /^[ \t]*\/\// { next }
  {
    text=$0; gsub(/"[^"]*"/, "", text); sub(/\/\/.*/, "", text)
    if (match(text, /^[ \t]*[A-Za-z_][A-Za-z0-9_.]*[ \t]*:/)) {
      prop=substr(text, 1, RLENGTH); gsub(/[ \t:]/, "", prop)
      if (prop !~ /^(case|default)/) {
        if ((level, prop) in first) print FILENAME ":" FNR ": " prop " (first in line " first[level, prop] ")"
        else first[level, prop]=FNR
      }
    }
    for (i=1; i<=length(text); i++) {
      c=substr(text, i, 1)
      if (c=="{") level++
      if (c=="}") {
        for (k in first) { split(k, part, SUBSEP); if (part[1]+0==level) delete first[k] }
        level--
      }
    }
  }' $files)
if [ -n "$twice" ]; then
  echo "ERROR: property set twice in the same QML object:"; echo "$twice"; fail=1
fi
# An ActionItem without an image shows a gear on the phone. Title bar actions have none.
noicon=$(awk '
  FNR==1 { inside=0; bar=0 }
  /^[ \t]*\/\// { next }
  {
    line=$0; gsub(/"[^"]*"/, "\"\"", line)
    if (line ~ /(dismissAction|acceptAction)[ \t]*:/) next_is_bar=1
    if (!inside && line ~ /(^|[ \t:\[])ActionItem[ \t]*\{/) { inside=1; depth=0; start=FNR; image=0; bar=next_is_bar; next_is_bar=0 }
    if (inside) {
      if (line ~ /imageSource[ \t]*:|image[ \t]*:/) image=1
      n=split(line, ch, "")
      for (i=1; i<=n; i++) { if (ch[i]=="{") depth++; else if (ch[i]=="}") depth-- }
      if (depth<=0) { if (!image && !bar) print FILENAME ":" start; inside=0 }
    }
  }' $files)
if [ -n "$noicon" ]; then
  echo "WARNING: ActionItem without imageSource shows a gear on the phone:"; echo "$noicon"
fi
[ "$fail" -eq 0 ] && echo "ok"
exit "$fail"
