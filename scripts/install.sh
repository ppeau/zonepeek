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
# What SteamVR loads: the shared compositor layer that cuts the zones (and Handpeek's hands) in the PC stream,
# ~/.local/share/peekengine, used from SteamVR's next start; only by vrcompositor. Handpeek 1.3's own layer is set
# aside meanwhile (two layers would change the same shaders) and put back by the uninstall. No service at boot (the
# "Start with SteamVR" service exists only if the user turns it on in the panel). Handpeek itself is never touched.
# peekengine's shared hand tracker (peek-tracker.service, also in ~/.local/share/peekengine): never started at boot,
# only by Zonepeek while a "Hand inside" zone can open or while it looks for your room, and it stops by itself.
set -euo pipefail

REPO="ppeau/zonepeek"
ASSET="zonepeek-linux-arm64.tar.gz"
PREFIX="${HOME}/.local/share/zonepeek"
VERSION="${ZONEPEEK_VERSION:-latest}"
VRCMD="/opt/steamvr/bin/linuxarm64/vrcmd"
MARK="${HOME}/.config/zonepeek/alpha-blending-on"
PEEK="${HOME}/.local/share/peekengine"
LAYERS="${HOME}/.local/share/vulkan/implicit_layer.d"

say() { printf '[zonepeek] %s\n' "$*"; }
die() { printf '[zonepeek] error: %s\n' "$*" >&2; exit 1; }

UNITS="${HOME}/.config/systemd/user"

if [ "${1:-}" = "--uninstall" ]; then
  systemctl --user stop zonepeek-holes.service peek-tracker.service >/dev/null 2>&1 || true
  rm -f "$UNITS/peek-tracker.service" "${HOME}/.config/peekengine/tracker.conf"
  rmdir "${HOME}/.config/peekengine" 2>/dev/null || true
  systemctl --user disable --now zonepeek-autostart.service >/dev/null 2>&1 || true
  rm -f "${HOME}/.config/systemd/user/zonepeek-autostart.service"
  systemctl --user daemon-reload >/dev/null 2>&1 || true
  if pgrep -x vrserver >/dev/null 2>&1; then
    # forgets the app, and turns the passthrough setting back off if zonepeek turned it on
    [ -x "$PREFIX/current/bin/zonepeek-holes" ] && "$PREFIX/current/bin/zonepeek-holes" --unregister >/dev/null 2>&1 || true
  else
    python3 - "$HOME/.config/openvr/config" "$([ -f "$MARK" ] && echo 1 || echo 0)" <<'PY'
import json, os, sys
cfg, alpha = sys.argv[1], sys.argv[2] == "1"
def edit(name, fn):
    p = os.path.join(cfg, name)
    try:
        d = json.load(open(p))
    except (OSError, ValueError):
        return
    if fn(d):
        json.dump(d, open(p, "w"), indent=3)
def alpha_off(d):
    c = d.get("camera", {})
    if alpha and c.get("forceSceneAlphaBlending"):
        c["forceSceneAlphaBlending"] = False
        return True
    return False
def forget_app(d):
    m = d.get("manifest_paths", [])
    keep = [x for x in m if not x.endswith("/zonepeek/zonepeek.vrmanifest")]
    d["manifest_paths"] = keep
    return len(keep) != len(m)
edit("steamvr.vrsettings", alpha_off)
edit("appconfig.json", forget_app)
PY
  fi
  rm -f "${HOME}/.local/share/applications/zonepeek.desktop"
  # the shared layer: gone; Handpeek 1.3's own layer back if Handpeek is still there (from SteamVR's next start)
  rm -f "$LAYERS/peek_holes.json"
  if [ -f "$PEEK/handpeek_holes.json.saved" ] && [ -d "${HOME}/.local/share/handpeek" ]; then
    mv -f "$PEEK/handpeek_holes.json.saved" "$LAYERS/handpeek_holes.json"
    say "Handpeek's own layer put back"
  fi
  rm -rf "${PEEK:?}" "/run/user/$(id -u)/zonepeek-zones" "/run/user/$(id -u)/peek-hands" "/run/user/$(id -u)/peek-tracker-clients" \
    "/run/user/$(id -u)/peek-frames" "/run/user/$(id -u)/zonepeek-room"
  rm -rf "${PREFIX:?}"
  say "restart SteamVR to unload the layer from the compositor"
  say "removed (your zones are kept in ~/.config/zonepeek: delete that folder to remove them too)"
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

# a running Zonepeek is closed first (it is started again from the menu)
systemctl --user stop zonepeek-holes.service >/dev/null 2>&1 || true
DEST="$PREFIX/versions/$TAG"
rm -rf "$DEST"; mkdir -p "$DEST"
tar -xzf "$TMP/$ASSET" -C "$DEST" --strip-components=1
ln -sfn "$DEST" "$PREFIX/current"

# The shared compositor layer that cuts the zones in the PC stream (see the top). Its variants of SteamVR's stream
# shaders are made first: without them the layer changes nothing.
mkdir -p "$PEEK/lib" "$LAYERS"
"$PREFIX/current/bin/zonepeek-holes" --make-shaders || die "could not prepare the shaders"
cp "$PREFIX/current/lib/libpeek_holes_layer.so" "$PEEK/lib/.new.so"
mv -f "$PEEK/lib/.new.so" "$PEEK/lib/libpeek_holes_layer.so"  # a new file: a running compositor keeps the old one
if [ -f "$LAYERS/handpeek_holes.json" ]; then
  mv -f "$LAYERS/handpeek_holes.json" "$PEEK/handpeek_holes.json.saved"
  say "Handpeek's own layer set aside: the shared one cuts its hands too"
fi
cat > "$LAYERS/peek_holes.json" <<EOJ
{
  "file_format_version": "1.2.0",
  "layer": {
    "name": "VK_LAYER_PEEK_HOLES",
    "type": "GLOBAL",
    "library_path": "$PEEK/lib/libpeek_holes_layer.so",
    "api_version": "1.3.0",
    "implementation_version": "1",
    "description": "Zonepeek and Handpeek: passthrough holes in the PC stream (vrcompositor only)",
    "functions": { "vkNegotiateLoaderLayerInterfaceVersion": "peek_holes_NegotiateLoaderLayerInterfaceVersion" },
    "disable_environment": { "PEEK_HOLES_DISABLE": "1" }
  }
}
EOJ

# peekengine's shared hand tracker (see the top): its files in ~/.local/share/peekengine, its settings, its service
systemctl --user stop peek-tracker.service >/dev/null 2>&1 || true
mkdir -p "$PEEK/bin" "$PEEK/lib/tracker" "${HOME}/.config/peekengine" "$UNITS"
for b in peek-tracker peek-trackerd; do
  cp "$PREFIX/current/bin/$b" "$PEEK/bin/.$b.new" && mv -f "$PEEK/bin/.$b.new" "$PEEK/bin/$b"
done
cp -P "$PREFIX/current/lib/tracker/"* "$PEEK/lib/tracker/"
cp "$PREFIX/current/lib/libopenvr_api.so" "$PEEK/lib/.openvr.new" && mv -f "$PEEK/lib/.openvr.new" "$PEEK/lib/libopenvr_api.so"
rm -rf "$PEEK/tracker"; cp -r "$PREFIX/current/share/zonepeek/tracker" "$PEEK/tracker"
cp "$PEEK/tracker/tracker.conf" "${HOME}/.config/peekengine/tracker.conf"
cat > "$UNITS/peek-tracker.service" <<EOU
[Unit]
Description=Hand tracker shared by Zonepeek and Handpeek (started by them, stops by itself)
After=steamvr.service

[Service]
ExecStart=$PEEK/bin/peek-tracker
Restart=on-failure
RestartSec=3
Nice=5
EOU
systemctl --user daemon-reload >/dev/null 2>&1 || true

# "Zonepeek" in the Frame's "Launch a program" menu
mkdir -p "${HOME}/.local/share/applications"
cat > "${HOME}/.local/share/applications/zonepeek.desktop" <<EOD
[Desktop Entry]
Type=Application
Name=Zonepeek
Comment=Passthrough zones you draw in your room
Exec=/usr/bin/systemd-run --user --unit=zonepeek-holes --collect $PREFIX/current/bin/zonepeek-holes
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
say "restart SteamVR once so its compositor loads the layer, then start Zonepeek from SteamVR's menu"
