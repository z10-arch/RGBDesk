#!/bin/sh
set -eu
cd "$(dirname "$0")"
docker build -t rgbdesk:desktop .
docker build -f Dockerfile.color -t rgbdesk:color .
docker build -f Dockerfile.vpn -t rgbdesk:vpn-base .
docker build --target tools -t rgbdesk:tools native
docker build -t rgbdesk:server native
docker build -f native/Dockerfile.gnome -t rgbdesk:gnome native
sh native/build.sh
