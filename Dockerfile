FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl dbus dbus-user-session sway foot pipewire pipewire-pulse wireplumber wl-clipboard xz-utils libgtk-3-0 libdbus-glib-1-2 libasound2t64 libxt6t64 fonts-dejavu-core && rm -rf /var/lib/apt/lists/*
RUN curl -fsSL -o /tmp/tailremote.deb https://github.com/LewisOrton/tailremote/releases/download/v2.4.0/tailremote-amd64.deb && echo '82552b7eae902438a5749015465cfbee616db0644bb5092aa12c9f8a95084102  /tmp/tailremote.deb' | sha256sum -c - && apt-get update && apt-get install -y /tmp/tailremote.deb && rm -rf /var/lib/apt/lists/* /tmp/tailremote.deb
RUN curl -fsSL 'https://download.mozilla.org/?product=firefox-latest&os=linux64&lang=en-US' -o /tmp/firefox.tar.xz && mkdir /opt/firefox && tar -xJf /tmp/firefox.tar.xz -C /opt/firefox --strip-components=1 && ln -s /opt/firefox/firefox /usr/local/bin/firefox && rm /tmp/firefox.tar.xz
RUN useradd -m -s /bin/bash tester && mkdir -p /home/tester/.config/sway && printf '%s\n' 'output HEADLESS-1 mode 1920x1080' 'seat seat0 fallback true' 'exec foot' > /home/tester/.config/sway/config && chown -R tester:tester /home/tester
RUN apt-get update && apt-get install -y --no-install-recommends \
    xwayland waybar wofi thunar thunar-archive-plugin file-roller \
    xfce4-settings xfce4-terminal mousepad ristretto pavucontrol \
    network-manager-gnome gvfs-backends xdg-user-dirs xdg-utils \
    xdg-desktop-portal-wlr xdg-desktop-portal-gtk \
    adwaita-icon-theme gnome-themes-extra fonts-noto-core \
    ffmpeg mpv pulseaudio-utils procps && rm -rf /var/lib/apt/lists/*
COPY firefox.desktop /usr/share/applications/firefox-local.desktop
COPY waybar-config /home/tester/.config/waybar/config
COPY sway-config /home/tester/.config/sway/config
RUN chown tester:tester /home/tester/.config/sway/config
COPY entrypoint.sh /usr/local/bin/entrypoint.sh
RUN chmod +x /usr/local/bin/entrypoint.sh
USER tester
ENV HOME=/home/tester XDG_RUNTIME_DIR=/tmp/runtime-tester WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman MOZ_ENABLE_WAYLAND=1
EXPOSE 7443/tcp
ENTRYPOINT ["/usr/local/bin/entrypoint.sh"]
