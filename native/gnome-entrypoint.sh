#!/bin/bash
set -eu
if [ -n "${TZ:-}" ] && [ -f "/usr/share/zoneinfo/$TZ" ]; then
  ln -sfn "/usr/share/zoneinfo/$TZ" /etc/localtime
  printf '%s\n' "$TZ" > /etc/timezone
fi
mkdir -p /run/dbus /tmp/.X11-unix /run/systemd/seats /run/systemd/sessions /run/systemd/users
chmod 1777 /tmp/.X11-unix
# The container has stopped before this entrypoint runs again.
rm -f /run/dbus/pid /run/dbus/system_bus_socket
rm -f /tmp/.X11-unix/X* /tmp/.X*-lock
rm -f /tmp/runtime-tester/wayland-0 /tmp/runtime-tester/wayland-0.lock /tmp/runtime-tester/pipewire-0 /tmp/runtime-tester/pipewire-0.lock /tmp/runtime-tester/pipewire-0-manager /tmp/runtime-tester/pipewire-0-manager.lock
dbus-daemon --system --fork
/usr/lib/systemd/systemd-logind &
exec runuser -u tester -- env HOME=/home/tester XDG_RUNTIME_DIR=/tmp/runtime-tester XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=GNOME RGB_GNOME_NATIVE=1 RGB_GNOME_VIRTUAL=1 bash -c '
mkdir -p "$XDG_RUNTIME_DIR";chmod 700 "$XDG_RUNTIME_DIR"
exec dbus-run-session -- bash -c '"'"'
printf %s "$DBUS_SESSION_BUS_ADDRESS" > /tmp/session-bus
pipewire & pipewire-pulse & wireplumber &
gnome-shell --headless --wayland --sm-disable &
shell_pid=$!
for i in $(seq 1 30);do
 if [ -S "$XDG_RUNTIME_DIR/wayland-0" ];then break;fi
 sleep 1
done
export WAYLAND_DISPLAY=wayland-0
dbus-update-activation-environment WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE
xfce4-terminal &
rgbdesk &
wait -n "$shell_pid" "$!"
'"'"'
'
