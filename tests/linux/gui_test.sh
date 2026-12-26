#!/usr/bin/env bash
# Drive the real desktop application on a private display and a private Trash.
set -euo pipefail
if [[ $1 != --isolated ]]; then
    exec dbus-run-session -- xvfb-run -a -s "-screen 0 1280x800x24" \
        timeout 45 bash "$0" --isolated "$(realpath "$1")"
fi

exe=$2
temp=$(mktemp -d)
app=
cleanup() {
    if [[ -n $app ]]; then kill "$app" 2>/dev/null || :; fi
    if [[ -s $temp/log ]]; then cat "$temp/log" >&2; fi
    rm -rf -- "$temp"
}
trap cleanup EXIT
export HOME="$temp/home" XDG_DATA_HOME="$temp/data" XDG_CONFIG_HOME="$temp/config"
export XDG_RUNTIME_DIR="$temp/runtime" XDG_CACHE_HOME="$temp/cache" GIO_USE_VFS=local
export GDK_BACKEND=x11 GDK_SCALE=1 GDK_DPI_SCALE=1 GTK_THEME=Adwaita
export GSETTINGS_BACKEND=memory NO_AT_BRIDGE=1 G_DEBUG=fatal-warnings LC_ALL=C.UTF-8
root="$temp/test files"
mkdir -p "$HOME" "$XDG_DATA_HOME" "$root/Alpha" "$root/Beta" "$root/Keep"
mkdir -m700 "$XDG_RUNTIME_DIR"
printf hello > "$root/Alpha/one"
printf a > "$root/Beta/a"
printf b > "$root/Beta/b"
printf c > "$root/Keep/c"
printf d > "$root/Keep/d"
printf safe > "$temp/sentinel"
ln -s "$temp/sentinel" "$root/Keep/link"
mkdir "$temp/load"
for ((i=0; i<6000; i++)); do : > "$temp/load/file$i"; done

# Both size columns must also be available over a connection with no display.
ln "$root/Alpha/one" "$root/Alpha/alias"
truncate -s 8G "$root/hole"
printf x > "$root/"$'raw\n\342'
env -u DISPLAY "$exe" --scan "$root" > "$temp/scan"
read -r allocated apparent errors mounts _ < <(tail -n1 "$temp/scan")
[[ $errors == 0 && $mounts == 0 ]]
[[ $((allocated + $(stat -c '%b' "$root") * 512)) == "$(du -sx -B1 "$root" | cut -f1)" ]]
[[ $apparent == "$(du -sx --apparent-size -B1 "$root" | cut -f1)" ]]
grep -Fq 'raw\x0A\xE2' "$temp/scan"
rm -- "$root/Alpha/alias" "$root/hole" "$root/"$'raw\n\342'
echo "Headless report matches du"

"$exe" "$root" >"$temp/log" 2>&1 &
app=$!

wait_for() {
    for ((i=0; i<80; i++)); do
        if "$@"; then return 0; fi
        kill -0 "$app" || break
        sleep .05
    done
    echo "Timed out: $*" >&2
    return 1
}
find_window() {
    xdotool search --all --onlyvisible --pid "$app" --name "$1" | head -n 1
}
key() { xdotool key --delay 35 "$@"; sleep .09; }
at() { [[ $(xdotool getwindowname "$win") == "$1 — Disk Space Analyzer" ]]; }
go() {
    key ctrl+l
    xdotool type --delay 4 -- "$1"
    key Return
    wait_for at "$1"
    sleep .15
}
wait_for find_window 'Disk Space Analyzer' >/dev/null
win=$(find_window 'Disk Space Analyzer')
xdotool windowfocus --sync "$win"
wait_for at "$root"
sleep .25
xdotool mousemove --window "$win" 80 133 click --repeat 2 --delay 80 1
wait_for at "$root/Keep"
key BackSpace
wait_for at "$root"
key ctrl+t
go "$root/Alpha"
key ctrl+1
wait_for at "$root"
key ctrl+Tab
wait_for at "$root/Alpha"
xdotool mousemove --window "$win" 90 160 keydown ctrl click 4 keyup ctrl
wait_for at "$root"
key ctrl+2
wait_for at "$root/Alpha"

# The tab menu must start a separate instance in the same directory.
xdotool mousemove --window "$win" 255 68 click 3
key Down Down Return
other_window() {
    xdotool search --onlyvisible --name '/Alpha — Disk Space Analyzer$' | grep -vx "$win" | head -1
}
wait_for other_window >/dev/null
second=$(other_window)
[[ $(xdotool getwindowpid "$second") != "$app" ]]
xdotool windowfocus "$second"
key ctrl+w
xdotool windowfocus "$win"
key BackSpace
wait_for at "$root"
key ctrl+w
wait_for at "$root"

# Close a tab while its worker is producing more rows than fit in the queue.
for ((n=0; n<3; n++)); do
    key ctrl+t ctrl+l
    xdotool type --delay 1 -- "$temp/load"
    key Return ctrl+w
    wait_for at "$root"
done

# The menu must preserve all selected paths, even if the list has been sorted.
go "$root/Beta"
xdotool mousemove --window "$win" 80 101 click 1
key ctrl+a
xdotool mousemove --window "$win" 80 133 click 3
key Down Return
copied=$(timeout 2 xclip -selection clipboard -o | sort)
[[ $copied == "$root/Beta/a"$'\n'"$root/Beta/b" ]]
key Delete
wait_for test -f "$XDG_DATA_HOME/Trash/files/a"
wait_for test -f "$XDG_DATA_HOME/Trash/files/b"
[[ ! -e $root/Beta/a && ! -e $root/Beta/b ]]

go "$root/Alpha"
key ctrl+a F2
wait_for find_window '^Rename$' >/dev/null
xdotool windowfocus "$(find_window '^Rename$')"
key ctrl+a
xdotool type renamed
key Return
wait_for test -f "$root/Alpha/renamed"
xdotool windowfocus "$win"
go "$root/Keep"
key ctrl+a shift+Delete
wait_for find_window '^Permanently delete 3 ' >/dev/null
xdotool windowfocus "$(find_window '^Permanently delete 3 ')"
key Escape
[[ -f $root/Keep/c && -f $root/Keep/d && -L $root/Keep/link ]]
xdotool windowfocus "$win"
key shift+Delete
wait_for find_window '^Permanently delete 3 ' >/dev/null
xdotool windowfocus "$(find_window '^Permanently delete 3 ')"
key Tab space
wait_for test ! -e "$root/Keep/c"
wait_for test ! -e "$root/Keep/d"
wait_for test ! -L "$root/Keep/link"
[[ $(cat "$temp/sentinel") == safe ]]
xdotool windowfocus "$win"
key F5 ctrl+t ctrl+w ctrl+w
wait "$app"
app=
echo "Linux window tests passed"
