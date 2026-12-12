#!/bin/sh
# playr-vlc packaging: build an installable, relocatable tarball bundle
# from this (already configured) forked VLC 3.0.x tree.
#
#   ./playr-package.sh
#
# Produces /tmp/opencode/playr-vlc-3.0.25-linux-<arch>.tar.gz containing
# a single top-level directory playr-vlc-3.0.25-linux-<arch>/ with
# bin/playr-vlc, lib/, share/ (+ README.playr-vlc.md at bundle root).
# See PLAYR-PRUNING.md for the configure profile this packages
# (playr-configure.sh) and docs/minimal-vlc-plan.md Phase 3 in playr.
#
# Idempotent: removes and recreates only its own stage/bundle paths,
# all guarded to live under /tmp/opencode. Does NOT rerun configure
# and does NOT push anything. Tarball/stage are never committed.
#
# Relocation: the tree is configured with an absolute --prefix
# (playr-configure.sh: /tmp/opencode/vlc-spike-install), so installed
# binaries carry that absolute path as DT_RUNPATH and would otherwise
# fall back to the *system* libvlc/libvlccore (same sonames) when the
# bundle is extracted elsewhere -- silently loading stock plugins
# instead of this fork's. (Reconfiguring with --prefix=/usr has the
# same problem, plus /usr/lib would win on an Arch target.) So after
# `make install DESTDIR=...` this script rewrites the RUNPATH of the
# main binary, vlc-cache-gen, the core libs and every plugin to the
# equivalent $ORIGIN-relative path (bin: $ORIGIN/../lib, plugins:
# $ORIGIN/../../.., etc.), preferring patchelf when available and
# otherwise using a shortening-only in-place dynstr patch via python3
# (the replacement must fit in the old string; it fails loudly if not).
# Plugin *discovery* then needs no env vars: on Linux
# config_GetLibDir() (src/linux/dirs.c) locates libvlccore via
# /proc/self/maps and derives <prefix>/lib/vlc from its real location,
# and the installed binary has no TOP_BUILDDIR/VLC_PLUGIN_PATH quirk
# (that define only applies to the build-tree vlc-static target).
set -eu
cd "$(dirname "$0")"
ROOT=$(pwd)

ARCH=$(uname -m)
VERSION=$(sed -n 's/^#define PACKAGE_VERSION "\([^"]*\)"/\1/p' config.h | head -1)
[ -n "$VERSION" ] || VERSION=3.0.25
BUNDLE_NAME="playr-vlc-$VERSION-linux-$ARCH"

STAGE=/tmp/opencode/playr-vlc-stage
BUNDLE_ROOT=/tmp/opencode
BUNDLE="$BUNDLE_ROOT/$BUNDLE_NAME"
TARBALL="$BUNDLE_ROOT/$BUNDLE_NAME.tar.gz"

# Safety: only ever delete paths under /tmp/opencode.
for p in "$STAGE" "$BUNDLE" "$TARBALL"; do
  case "$p" in
    /tmp/opencode/*) ;;
    *) echo "playr-package: refusing path outside /tmp/opencode: $p" >&2; exit 1 ;;
  esac
done

# playr artwork/desktop source: sibling playr repo by default.
PLAYR_DIR=${PLAYR_DIR:-"$ROOT/../playr"}
SVG_SRC="$PLAYR_DIR/packaging/playr.svg"
[ -f "$SVG_SRC" ] || { echo "playr-package: missing icon source: $SVG_SRC (set PLAYR_DIR)" >&2; exit 1; }

PREFIX=$(sed -n 's/^prefix = //p' Makefile | head -1)
case "$PREFIX" in
  /*) ;;
  *) echo "playr-package: configured prefix is not absolute: '$PREFIX'" >&2; exit 1 ;;
esac
SRC_PREFIX="$STAGE$PREFIX"
CONFIG_LIBDIR="$PREFIX/lib"

echo "playr-package: version=$VERSION arch=$ARCH prefix=$PREFIX"
echo "playr-package: incremental make -j$(nproc)"
make -j"$(nproc)"

echo "playr-package: make install DESTDIR=$STAGE"
rm -rf "$STAGE"
make install DESTDIR="$STAGE" >/tmp/opencode/playr-vlc-install.log 2>&1
[ -x "$SRC_PREFIX/bin/vlc" ] || { echo "playr-package: staged bin/vlc not found under $SRC_PREFIX" >&2; exit 1; }

echo "playr-package: assembling $BUNDLE"
rm -rf "$BUNDLE"
mkdir -p "$BUNDLE"
cp -a "$SRC_PREFIX/bin" "$SRC_PREFIX/lib" "$SRC_PREFIX/share" "$BUNDLE/"

# Installed bin/ contains vlc (the real ELF; there is no vlc-static at
# install time), vlc-wrapper (setuid root helper, dropped: not needed
# for normal playback) and cvlc/rvlc/qvlc shell wrappers that hardcode
# the configure prefix (dropped; equivalents are `playr-vlc -I dummy`,
# `-I rc` and the default Qt GUI respectively -- see bundle README).
rm -f "$BUNDLE/bin/vlc-wrapper" "$BUNDLE/bin/cvlc" "$BUNDLE/bin/rvlc" "$BUNDLE/bin/qvlc"
mv "$BUNDLE/bin/vlc" "$BUNDLE/bin/playr-vlc"
# Rename only: no bin/vlc symlink is kept (documented in bundle README).

# libtool .la files embed build-tree paths and are unused at runtime.
find "$BUNDLE/lib" -name '*.la' -delete

# --- RUNPATH relocation to $ORIGIN-relative -------------------------------
echo "playr-package: rewriting RUNPATH under $CONFIG_LIBDIR to \$ORIGIN-relative"
python3 - "$BUNDLE" "$CONFIG_LIBDIR" <<'PYEOF'
import os, shutil, subprocess, sys

bundle, config_libdir = sys.argv[1], sys.argv[2]
bundle_lib = os.path.join(bundle, "lib")
patchelf = shutil.which("patchelf")
patched, seen = 0, set()

vlc_lib = os.path.join(bundle_lib, "vlc")
plugins_dir = os.path.join(vlc_lib, "plugins")

def origin_runpath(path):
    # Plugins need both lib/ (libvlccore) and lib/vlc/ (aux libs such as
    # libvlc_pulse.so.0 / libvlc_xcb_events.so.0); everything else needs
    # just the dir holding libvlc/libvlccore relative to itself.
    here = os.path.dirname(path)
    def rel_to(target):
        rel = os.path.relpath(target, here)
        return "$ORIGIN" if rel == "." else "$ORIGIN/" + rel
    if here == plugins_dir or here.startswith(plugins_dir + os.sep):
        return rel_to(bundle_lib) + ":" + rel_to(vlc_lib)
    return rel_to(bundle_lib)

for root, _dirs, files in os.walk(bundle):
    for name in files:
        path = os.path.join(root, name)
        if os.path.islink(path):
            continue
        real = os.path.realpath(path)
        if real in seen:
            continue
        seen.add(real)
        with open(path, "rb") as f:
            head = f.read(4)
        if head != b"\x7fELF":
            continue
        new = origin_runpath(path)
        if patchelf:
            subprocess.run([patchelf, "--set-rpath", new, path], check=True)
        else:
            # Shortening-only in-place patch: replace exact NUL-terminated
            # DT_RUNPATH strings (either "<libdir>" or the two-entry
            # "<libdir>:<libdir>/vlc" some plugins carry) with the
            # $ORIGIN form, NUL-padding the slack. Occurrences followed
            # by '/' (e.g. PKGLIBDIR ".../lib/vlc" in libvlccore, a
            # fallback never reached via the /proc/self/maps path) are
            # deliberately left alone.
            old = config_libdir.encode()
            forms = [old + b":" + old + b"/vlc\x00", old + b"\x00"]
            with open(path, "r+b") as f:
                data = f.read()
                hit = next((n for n in forms if n in data), None)
                if hit is None:
                    continue
                if len(new) > len(hit) - 1:
                    sys.exit(f"patchelf unavailable and replacement {new!r} "
                             f"does not fit in {hit!r} for {path}")
                repl = new.encode() + b"\x00" * (len(hit) - len(new))
                f.seek(0)
                f.write(data.replace(hit, repl))
        patched += 1

# Fail loudly if any ELF still carries the configured libdir as a
# standalone (RUNPATH) string.
leftovers = []
for root, _dirs, files in os.walk(bundle):
    for name in files:
        path = os.path.join(root, name)
        if os.path.islink(path):
            continue
        with open(path, "rb") as f:
            data = f.read()
        if data[:4] == b"\x7fELF" and config_libdir.encode() + b"\x00" in data:
            leftovers.append(path)
if leftovers:
    sys.exit(f"unrelocated RUNPATH left in: {leftovers}")
print(f"playr-package: RUNPATH rewritten on {patched} ELF files "
      f"({'patchelf' if patchelf else 'python3 in-place patch'})")
PYEOF
readelf -d "$BUNDLE/bin/playr-vlc" | grep -E 'RUNPATH|RPATH' || true

# Regenerate the plugin cache inside the bundle (install-time cache was
# generated under DESTDIR paths). Patched RUNPATH + maps-based libdir
# resolution make this work with a clean environment.
echo "playr-package: regenerating plugins.dat in bundle"
env -u LD_LIBRARY_PATH -u VLC_PLUGIN_PATH -u VLC_DATA_PATH \
  "$BUNDLE/lib/vlc/vlc-cache-gen" "$BUNDLE/lib/vlc/plugins"

# --- Desktop entry + icon (adapted from playr's packaging/)---------------
mkdir -p "$BUNDLE/share/applications" \
         "$BUNDLE/share/icons/hicolor/scalable/apps"
rm -f "$BUNDLE"/share/applications/vlc*.desktop
cat > "$BUNDLE/share/applications/playr-vlc.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=playr-vlc
GenericName=Search and Play
Comment=Search for films and episodes and play them with playr and playr-vlc
Exec=playr-vlc
Icon=playr
Terminal=false
Categories=AudioVideo;Player;Video;
StartupWMClass=playr-vlc
EOF
cp "$SVG_SRC" "$BUNDLE/share/icons/hicolor/scalable/apps/playr.svg"

# --- Bundle README ----------------------------------------------------------
GIT_HEAD=$(git rev-parse HEAD 2>/dev/null || echo unknown)
cat > "$BUNDLE/README.playr-vlc.md" <<EOF
# playr-vlc $VERSION (linux-$ARCH) — minimal-profile fork

A pruned fork of VLC 3.0.x whose Qt GUI carries the native **playr
Search** panel (Tools → playr Search…, or Ctrl+K): search films and
episodes through the \`playr\` backend binary and play results in-VLC.

## Run

Extract this tarball anywhere, then:

    ./bin/playr-vlc

The bundle is relocatable: binaries find their libraries and plugins
via \$ORIGIN-relative RUNPATHs and libvlccore's location, no
LD_LIBRARY_PATH/VLC_PLUGIN_PATH/VLC_DATA_PATH needed. Only \`bin/playr-vlc\`
exists — there is intentionally no \`bin/vlc\` symlink (rename only).
System libraries are still required (Qt6, ffmpeg libavcodec/libavformat,
PulseAudio/ALSA, XCB/Wayland client libs, etc. — e.g. Arch \`ffmpeg qt6-base\`
and friends), as with any VLC build.

## playr backend (required for search)

The panel shells out to the \`playr\` binary, resolved in this order:
\$PLAYR_BIN, a \`playr\` binary next to \`playr-vlc\` in \`bin/\`, then \$PATH.
Either export the backend path:

    PLAYR_BIN=/path/to/playr ./bin/playr-vlc

or drop a \`playr\` binary into this bundle's \`bin/\` directory.
Without it the player still runs; search/history stay empty.
(Upstream playr: https://github.com/SupremeGard/playr — build with cargo.)

Removed upstream launchers: \`cvlc\` dropped (−I dummy equivalent:
\`playr-vlc -I dummy\`), \`rvlc\` (\`-I rc\`), \`qvlc\` (Qt is the default);
\`vlc-wrapper\` (setuid root helper) is not shipped.

## Known losses vs stock VLC (minimal profile)

Full audit: PLAYR-PRUNING.md in the source fork. Summary: no Lua
(the native panel replaces it; the "Unable to load extensions module"
log line is expected), no DVD/Blu-ray/VCD/CD capture, webcam/screen/
VNC capture, no SMB/NFS/SFTP/UPnP/mDNS/MTP, no skins/ncurses, no
D-Bus/MPRIS or desktop notifications, no VA-API/VDPAU/QSV hardware
decode (software avcodec only), no native AV1/VP8-9/Opus/Vorbis/
Theora/OGG/PNG/JPEG plugins (those formats still play via
avcodec/avformat), no encoding/transcoding or sout/vlm streaming,
no Chromecast, English-only UI (--disable-nls), and \`xdg_screensaver\`
screen-inhibition remains. 262 plugin .so ship (stock: 331), about
36% smaller stripped.

## Provenance / licence

Based on VLC 3.0.x at upstream commit \`9101544\` (reports version
3.0.25), plus playr fork commits: \`3756a70\` (Qt search panel),
\`25fcb1f\` (minimal configure + pruning audit), \`744ba15\`/\`27b61c5\`
(panel double-delete crash fix). Packaged from fork commit
\`$GIT_HEAD\` by playr-package.sh.
Source: https://github.com/SupremeGard/vlc (branch playr/minimal-profile).

VLC is free software under the GNU General Public License v2 or later
(see COPYING in the source tree); this combined binary distributes
under GPLv2+. The upstream playr backend remains MIT-licensed and is
not included in this bundle.
EOF

# --- Self-check at the relocated bundle path (clean env) -------------------
echo "playr-package: --version self-check (clean env, bundle path)"
env -i PATH=/usr/bin:/bin HOME=/tmp/opencode "$BUNDLE/bin/playr-vlc" --version | head -2

# --- Tarball -----------------------------------------------------------------
echo "playr-package: creating $TARBALL"
rm -f "$TARBALL"
tar -cf - -C "$BUNDLE_ROOT" "$BUNDLE_NAME" | gzip -9 > "$TARBALL.tmp"
mv "$TARBALL.tmp" "$TARBALL"

PLUGINS=$(find "$BUNDLE/lib/vlc/plugins" -name '*.so' | wc -l)
echo "playr-package: done"
echo "tarball:  $TARBALL"
echo "sha256:   $(sha256sum "$TARBALL" | cut -d' ' -f1)"
du -h "$TARBALL" | sed 's/\t/  (tarball) /'
du -sh "$BUNDLE" | sed 's/\t/  (expanded bundle) /'
echo "plugins:  $PLUGINS .so under lib/vlc/plugins"
