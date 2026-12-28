#!/bin/sh
# Build Wheelwriter Writer and wrap it as a double-clickable app.
#   ./make_app.sh            -> WheelwriterWriter.app in this folder
set -e
cd "$(dirname "$0")"
swift build -c release
APP=WheelwriterWriter.app
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$(swift build -c release --show-bin-path)/WheelwriterWriter" "$APP/Contents/MacOS/"
# Fonts the app loads itself (for example Script 12 Pitch).
mkdir -p "$APP/Contents/Resources/Fonts"
find . -path ./.build -prune -o -path "./$APP" -prune -o \( -iname '*.otf' -o -iname '*.ttf' \) -print |
    while read -r f; do cp "$f" "$APP/Contents/Resources/Fonts/"; done
# App icon: AppIcon.png (1024 x 1024) -> AppIcon.icns.
if [ -f AppIcon.png ]; then
    ICONSET=$(mktemp -d)/AppIcon.iconset
    mkdir -p "$ICONSET"
    for s in 16 32 128 256 512; do
        sips -z $s $s AppIcon.png --out "$ICONSET/icon_${s}x${s}.png" >/dev/null
        d=$((s * 2))
        sips -z $d $d AppIcon.png --out "$ICONSET/icon_${s}x${s}@2x.png" >/dev/null
    done
    iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/AppIcon.icns"
fi
cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>Wheelwriter Writer</string>
  <key>CFBundleDisplayName</key><string>Wheelwriter Writer</string>
  <key>CFBundleIdentifier</key><string>local.wheelwriter.writer</string>
  <key>CFBundleExecutable</key><string>WheelwriterWriter</string>
  <key>CFBundleIconFile</key><string>AppIcon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>0.1</string>
  <key>CFBundleVersion</key><string>1</string>
  <key>LSMinimumSystemVersion</key><string>12.0</string>
  <key>NSPrincipalClass</key><string>NSApplication</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
PLIST
# Make Finder and the Dock notice a changed icon.
touch "$APP"
echo "Built $APP"
