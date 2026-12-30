#!/bin/sh
# Install only to this account. With --autostart the login entry starts in the tray.
set -eu
cd "$(dirname "$0")"
case "${1:-}" in
    ''|--autostart) ;;
    *) echo 'Usage: ./install.sh [--autostart]' >&2; exit 2 ;;
esac
bin="$HOME/.local/bin/medallion"
data="${XDG_DATA_HOME:-$HOME/.local/share}"
config="${XDG_CONFIG_HOME:-$HOME/.config}"
if [ ! -x target/release/medallion ]; then
    cargo build --release --locked
fi
install -Dm755 target/release/medallion "$bin.new"
mv -f "$bin.new" "$bin"
ln -sfn target/release/medallion Medallion
install -Dm644 assets/medallion.svg "$data/icons/hicolor/scalable/apps/medallion.svg"
mkdir -p "$data/applications"
cat > "$data/applications/medallion.desktop" <<EOF
[Desktop Entry]
Version=1.0
Type=Application
Name=Medallion
GenericName=Game clip recorder
GenericName[ru]=Запись и монтаж клипов
Comment=Capture highlights and prepare video clips for Discord
Comment[ru]=Сохраняйте игровые моменты и готовьте видео для Discord
Exec="$bin" %f
Icon=medallion
Terminal=false
StartupNotify=true
Categories=AudioVideo;Video;Recorder;
Keywords=clip;replay;record;Discord;Medal;клип;реплей;запись;
MimeType=video/mp4;video/x-matroska;video/webm;video/quicktime;
EOF
if [ "${1:-}" = --autostart ]; then
    mkdir -p "$config/autostart"
    cat > "$config/autostart/medallion.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Medallion
Exec="$bin" --background
Icon=medallion
Terminal=false
StartupNotify=false
EOF
fi
if command -v update-desktop-database >/dev/null; then
    update-desktop-database "$data/applications"
fi
echo "Medallion: $bin"
