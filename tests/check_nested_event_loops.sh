#!/usr/bin/env bash
# Fails if the sources call a nested event loop that devel-docs/demodal_plan.md removed:
# the static QMessageBox::warning/critical/question/information/about(...),
# QFileDialog::get...(), QInputDialog::get...(), processEvents(), or a dialog's
# exec() (no arguments: QMenu::exec(pos) and QDrag::exec(actions) are allowed).
# Use the non-blocking helpers in src/libkst/interactive.h instead.
#
# Known sites that are still allowed are listed in nested_event_loops.allow, one per line as
#   <path relative to the source root>|<text that the offending line contains>
# Remove a line there when its site is fixed; the check fails on lines that match nothing.
#
# Usage: check_nested_event_loops.sh [source root]   (default: the parent of this directory)

set -u
here=$(cd "$(dirname "$0")" && pwd)
root=${1:-$(dirname "$here")}
allow="$here/nested_event_loops.allow"
cd "$root" || exit 2

pattern='QMessageBox::(warning|critical|question|information|about|aboutQt)[[:space:]]*\(|QFileDialog::get[A-Za-z]*[[:space:]]*\(|QInputDialog::get[A-Za-z]*[[:space:]]*\(|processEvents[[:space:]]*\(|(\.|->)exec[[:space:]]*\([[:space:]]*\)'

if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  files=$(git ls-files -- 'src/*.cpp' 'src/*.h' 'src/*.c')
else
  files=$(find src -name '*.cpp' -o -name '*.h' -o -name '*.c')
fi

# path:line:text, with // comments and comment-block lines (" * ...") dropped first.
hits=$(echo "$files" | xargs grep -nE "$pattern" /dev/null |
  awk -F: '{ text = substr($0, length($1) + length($2) + 3);
             code = text; sub(/\/\/.*/, "", code);
             if (code ~ /^[[:space:]]*\*/ || code ~ /^[[:space:]]*\/\*/) next;
             if (code ~ /QMessageBox::|QFileDialog::get|QInputDialog::get|processEvents|exec[[:space:]]*\([[:space:]]*\)/) print }')

status=0
used=()
while IFS= read -r hit; do
  [ -z "$hit" ] && continue
  path=${hit%%:*}
  rest=${hit#*:}
  text=${rest#*:}
  ok=0
  n=0
  while IFS= read -r entry; do
    n=$((n + 1))
    case "$entry" in ''|'#'*) continue ;; esac
    apath=${entry%%|*}
    atext=${entry#*|}
    if [ "$apath" = "$path" ] && [[ "$text" == *"$atext"* ]]; then
      ok=1
      used+=("$n")
    fi
  done < "$allow"
  if [ $ok = 0 ]; then
    echo "nested event loop: $hit" >&2
    status=1
  fi
done <<< "$hits"

# Allowlist lines that no longer match anything: the site was fixed, shorten the list.
n=0
while IFS= read -r entry; do
  n=$((n + 1))
  case "$entry" in ''|'#'*) continue ;; esac
  if [[ ! " ${used[*]-} " == *" $n "* ]]; then
    echo "$(basename "$allow"):$n matches nothing any more, remove it: $entry" >&2
    status=1
  fi
done < "$allow"

if [ $status = 0 ]; then
  echo "no new nested event loops"
else
  echo "Use the non-blocking helpers in src/libkst/interactive.h; see devel-docs/demodal_plan.md." >&2
fi
exit $status
