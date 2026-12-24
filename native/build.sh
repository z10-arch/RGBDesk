#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p ../dist
docker run --rm -v "$PWD:/src:ro" -v "$(cd ../dist && pwd):/out" -w /src --entrypoint x86_64-w64-mingw32-g++ rgbdesk:tools -std=c++17 -O3 -static -s -mwindows client.cpp -o /out/RGBDesk.exe -ld2d1 -lwindowscodecs -lole32 -luuid -lws2_32 -lwinmm -lmfplat -lmfuuid -lmf -ld3d11 -ldxgi
cp ../dist/RGBDesk.exe ../dist/RGBDesk-GNOME.exe
