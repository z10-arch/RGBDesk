#!/bin/sh
set -eu
cd "$(dirname "$0")"
mode=${1:-both}
case "$mode" in sway|gnome|both) ;; *) echo "Usage: $0 [sway|gnome|both]" >&2; exit 1;; esac
umask 077
TR_VPN_IP=${TR_VPN_IP:-$(tailscale ip -4)}
export TR_VPN_IP
# Keep the desktop clock on the host zone. A UTC GNOME clock coincided with YouTube stopping playback.
DESKTOP_TZ=${DESKTOP_TZ:-$(timedatectl show -p Timezone --value 2>/dev/null || true)}
if [ -z "$DESKTOP_TZ" ] && [ -f /etc/timezone ]; then
  DESKTOP_TZ=$(cat /etc/timezone)
fi
DESKTOP_TZ=${DESKTOP_TZ:-Asia/Kolkata}
export DESKTOP_TZ
if ! printf '%s\n' "$TR_VPN_IP" | python3 -c 'import ipaddress,sys; ipaddress.IPv4Address(sys.stdin.read().strip())'; then
  echo "Set TR_VPN_IP to the server VPN IPv4 address." >&2
  exit 1
fi
test -f .key || openssl rand -hex 16 > .key
RGB_KEY=$(cat .key)
test "${#RGB_KEY}" = 32
export RGB_KEY
mkdir -p dist
cp .key dist/access.key
printf '%s\n' "$TR_VPN_IP" > dist/server.txt
# Named volumes persist desktop files across container recreation.
start_desktop() {
  name=$1
  image=$2
  volume=$3
  if docker container inspect "$name" >/dev/null 2>&1; then
    docker start "$name"
  else
    docker run -d --name "$name" --init --network host --shm-size=2g \
      --restart on-failure:3 -e RGB_KEY -e TR_VPN_IP -e TZ="$DESKTOP_TZ" \
      -v "$volume:/home/tester" "$image"
  fi
}
case "$mode" in sway|both) start_desktop rgbdesk-sway rgbdesk:server rgbdesk-sway-home;; esac
case "$mode" in gnome|both) start_desktop rgbdesk-gnome rgbdesk:gnome rgbdesk-gnome-home;; esac
printf 'Client configuration written to %s/dist. Copy access.key beside the client, start it, and enter the instance IP address.\n' "$PWD"
