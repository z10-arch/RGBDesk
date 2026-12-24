#!/bin/sh
set -eu
: "${TR_VPN_IP:?Set the server VPN IPv4 address}"
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
exec dbus-run-session -- bash -c '
  pipewire &
  pipewire-pulse &
  wireplumber &
  export XDG_CURRENT_DESKTOP=sway XDG_SESSION_TYPE=wayland
  rm -f "$XDG_RUNTIME_DIR"/wayland-{0,1}{,.lock} "$XDG_RUNTIME_DIR"/sway-ipc*.sock
  sway &
  sway_pid=$!
  trap "kill $sway_pid 2>/dev/null || true" TERM INT EXIT
  i=0
  while [ ! -S "$XDG_RUNTIME_DIR/wayland-1" ] && [ ! -S "$XDG_RUNTIME_DIR/wayland-0" ]; do
    kill -0 "$sway_pid" 2>/dev/null || exit 1
    i=$((i+1)); [ "$i" -lt 30 ] || exit 1
    sleep 1
  done
  if [ -S "$XDG_RUNTIME_DIR/wayland-1" ]; then export WAYLAND_DISPLAY=wayland-1; else export WAYLAND_DISPLAY=wayland-0; fi
  export XDG_CURRENT_DESKTOP=sway XDG_SESSION_TYPE=wayland
  tailremote up --web-dir /opt/source/web --port 7445 --direct --no-serve --allow-local &
  wait -n "$sway_pid" "$!"
  exit 1
'
