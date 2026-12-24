#!/usr/bin/env bash
# zonepeek installer / updater for the Steam Frame.
#
#   curl -fsSL https://raw.githubusercontent.com/ppeau/zonepeek/main/scripts/install.sh | bash
#   ... | bash -s -- --uninstall     remove everything zonepeek put on the headset
#
# Options (environment variables):
#   ZONEPEEK_VERSION=v0.1.0   install a given release tag (default: latest)
#   ZONEPEEK_TARBALL=/path    install a local tarball instead (used by scripts/deploy.ps1)
#   GITHUB_TOKEN=...          needed only while the repository is private
#
# Installs into ~/.local/share/zonepeek (no root needed, SteamOS root is read-only):
#   versions/<tag>/   each installed version
#   current -> versions/<tag>
# The parts shared with Handpeek (the compositor layer that cuts the zones, the hand tracker, the library that hands it
# the camera pictures) go into ~/.local/share/peekengine: see share/zonepeek/engine-install.sh. They are used from
# SteamVR's next start. No service at boot (the "Start with SteamVR" service exists only if the user turns it on in the
# panel). Handpeek itself is never touched.
set -euo pipefail

REPO="ppeau/zonepeek"
ASSET="zonepeek-linux-arm64.tar.gz"
PREFIX="${HOME}/.local/share/zonepeek"
VERSION="${ZONEPEEK_VERSION:-latest}"
VRCMD="/opt/steamvr/bin/linuxarm64/vrcmd"
UNITS="${HOME}/.config/systemd/user"

say() { printf '[zonepeek] %s\n' "$*"; }
die() { printf '[zonepeek] error: %s\n' "$*" >&2; exit 1; }

if [ "${1:-}" = "--uninstall" ]; then
  systemctl --user stop zonepeek-holes.service >/dev/null 2>&1 || true
  if pkill -TERM -x zonepeek-holes 2>/dev/null; then  # started from SteamVR's menu: not that service
    for _ in 1 2 3 4 5 6 7 8 9 10; do pgrep -x zonepeek-holes >/dev/null || break; sleep 0.5; done
  fi
  systemctl --user disable --now zonepeek-autostart.service >/dev/null 2>&1 || true
  rm -f "$UNITS/zonepeek-autostart.service" "${HOME}/.local/share/applications/zonepeek.desktop"
  PEEK_RESTART=0
  if [ -f "$PREFIX/current/share/zonepeek/engine-install.sh" ]; then
    . "$PREFIX/current/share/zonepeek/engine-install.sh"
    peek_unregister zonepeek       # forgets the app, and turns the passthrough setting back off if nothing else needs it
    peek_uninstall_engine zonepeek  # the shared parts go if Handpeek doesn't use them
  fi
  rm -rf "/run/user/$(id -u)/zonepeek-zones" "/run/user/$(id -u)/zonepeek-room" "/run/user/$(id -u)"/zonepeek-icon-*.png "${PREFIX:?}"
  [ "$PEEK_RESTART" = 1 ] && say "restart SteamVR to unload the layer from the compositor"
  say "removed (your zones are kept in ~/.config/zonepeek, and your room in ~/.config/peekengine: delete them to remove them too)"
  exit 0
fi

[ "$(uname -m)" = "aarch64" ] || die "this build is for the Steam Frame (aarch64), not $(uname -m)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

if [ -n "${ZONEPEEK_TARBALL:-}" ]; then
  cp "$ZONEPEEK_TARBALL" "$TMP/$ASSET"
  TAG="local-$(date +%Y%m%d-%H%M%S)"
else
  command -v python3 >/dev/null || die "python3 is required"
  AUTH=()
  [ -n "${GITHUB_TOKEN:-}" ] && AUTH=(-H "Authorization: Bearer ${GITHUB_TOKEN}")
  if [ "$VERSION" = "latest" ]; then API="https://api.github.com/repos/${REPO}/releases/latest"
  else API="https://api.github.com/repos/${REPO}/releases/tags/${VERSION}"; fi
  curl -fsSL "${AUTH[@]}" -H "Accept: application/vnd.github+json" "$API" -o "$TMP/release.json" \
    || die "cannot read release info (private repo? set GITHUB_TOKEN)"
  python3 - "$TMP/release.json" > "$TMP/assets.txt" <<'PY'
import json, sys
r = json.load(open(sys.argv[1]))
print(r["tag_name"])
for a in r.get("assets", []):
    print(a["name"], a["url"])
PY
  TAG="$(head -n1 "$TMP/assets.txt")"
  url_of() { awk -v n="$1" 'NR>1 && $1==n {print $2}' "$TMP/assets.txt"; }
  TAR_URL="$(url_of "$ASSET")"; SUM_URL="$(url_of SHA256SUMS)"
  [ -n "$TAR_URL" ] && [ -n "$SUM_URL" ] || die "release $TAG is missing files"
  if [ -L "$PREFIX/current" ] && [ "$(basename "$(readlink "$PREFIX/current")")" = "$TAG" ]; then
    say "already up to date ($TAG)"; exit 0
  fi
  say "downloading $TAG"
  for pair in "$ASSET $TAR_URL" "SHA256SUMS $SUM_URL"; do
    set -- $pair
    curl -fsSL "${AUTH[@]}" -H "Accept: application/octet-stream" "$2" -o "$TMP/$1" || die "download failed: $1"
  done
  (cd "$TMP" && grep " ${ASSET}\$" SHA256SUMS | sha256sum -c --quiet -) || die "checksum mismatch"
fi

# A Zonepeek that runs is closed: it would go on with its old parts.
systemctl --user stop zonepeek-holes.service >/dev/null 2>&1 || true
if pkill -TERM -x zonepeek-holes 2>/dev/null; then  # started from SteamVR's menu: not that service
  for _ in 1 2 3 4 5 6 7 8 9 10; do pgrep -x zonepeek-holes >/dev/null || break; sleep 0.5; done
fi
DEST="$PREFIX/versions/$TAG"
rm -rf "$DEST"; mkdir -p "$DEST"
tar -xzf "$TMP/$ASSET" -C "$DEST" --strip-components=1
ln -sfn "$DEST" "$PREFIX/current"

# The layer's variants of SteamVR's stream shaders, made from this headset's own files: without them it changes nothing.
"$PREFIX/current/bin/zonepeek-holes" --make-shaders || die "could not prepare the shaders"
# The parts shared with Handpeek (see the top)
. "$PREFIX/current/share/zonepeek/engine-install.sh"
peek_install_engine zonepeek
# "Start with SteamVR" turned on with an earlier version: its service gets the same clean-up as the menu entry
AUTO="${HOME}/.config/systemd/user/zonepeek-autostart.service"
if [ -f "$AUTO" ] && ! grep -q peek-settle "$AUTO"; then
  sed -i 's|--collect |--collect --property=ExecStopPost=%h/.local/share/peekengine/bin/peek-settle |' "$AUTO"
  systemctl --user daemon-reload >/dev/null 2>&1 || true
fi

# "Zonepeek" in the Frame's "Launch a program" menu
mkdir -p "${HOME}/.local/share/applications"
cat > "${HOME}/.local/share/applications/zonepeek.desktop" <<EOD
[Desktop Entry]
Type=Application
Name=Zonepeek
Comment=Passthrough zones you draw in your room
Exec=/usr/bin/systemd-run --user --unit=zonepeek-holes --collect --property=ExecStopPost=${HOME}/.local/share/peekengine/bin/peek-settle $PREFIX/current/bin/zonepeek-holes
Icon=$PREFIX/current/share/zonepeek/zonepeek.png
Terminal=false
Categories=Utility;
EOD

# "Zonepeek" in SteamVR's menu (started by the user only). Needs SteamVR running.
if pgrep -x vrserver >/dev/null 2>&1; then
  "$PREFIX/current/bin/zonepeek-holes" --register || say "could not register the SteamVR app (run: zonepeek-holes --register)"
fi
ls -1dt "$PREFIX"/versions/* 2>/dev/null | tail -n +4 | xargs -r rm -rf
say "installed $TAG -> $DEST"
[ "$PEEK_RESTART" = 1 ] && say "restart SteamVR once so it loads what changed"
say "start Zonepeek from SteamVR's menu"
