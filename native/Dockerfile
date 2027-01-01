FROM rgbdesk:vpn-base AS tools
USER root
WORKDIR /opt/source
RUN apt-get update && apt-get install -y --no-install-recommends g++-mingw-w64-x86-64-posix libturbojpeg0-dev libpng-dev libpulse-dev libavcodec-dev libavutil-dev libswscale-dev
FROM tools
COPY server.c wire.h avc-server.h network-control.h encoder-tuner.h tile-diff.h linux/src/
COPY patch-wheel.py /tmp/patch-wheel.py
COPY patch-gnome.py /tmp/patch-gnome.py
COPY mutter-session.h linux/src/capture/
RUN python3 /tmp/patch-wheel.py && python3 /tmp/patch-gnome.py
RUN sed -i 's|add_executable(tailremote ${TR_LINUX_SOURCES})|list(FILTER TR_LINUX_SOURCES EXCLUDE REGEX "main[.]c$")\nadd_executable(tailremote src/server.c ${TR_LINUX_SOURCES})\ntarget_link_libraries(tailremote PRIVATE turbojpeg png pulse-simple avcodec avutil swscale)|' linux/CMakeLists.txt && cmake --build build --target tailremote -j4 && cp build/tailremote /usr/local/bin/rgbdesk
RUN sed -i 's|^  tailremote up .*|  rgbdesk \&|' /usr/local/bin/entrypoint.sh
USER tester
WORKDIR /home/tester
