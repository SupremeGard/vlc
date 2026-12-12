#!/bin/sh
# playr minimal-profile configure recipe for the forked VLC 3.0.x tree
# (base: upstream 3.0.x @ 9101544 + playr search panel @ 3756a70).
#
# Usage (from the fork root, after ./bootstrap on a fresh clone):
#   ./playr-configure.sh
#   make -j12
# Re-running on an already-built tree: `make distclean` first, otherwise
# stale plugin .so files from the previous profile linger in modules/.libs
# and inflate both the plugin count and `vlc --list`.
#
# Strategy: keep only what the playr panel experience needs -- Qt GUI,
# file/http(s) access, avcodec/avformat/swscale decode+demux (system
# ffmpeg), Wayland/XCB video outputs, PulseAudio/ALSA audio, subtitle
# rendering (freetype + libass), hotkeys -- and disable every optional
# module that is reachable via a configure switch. See PLAYR-PRUNING.md
# for the full audit, per-round measurements and known losses.
#
# Size note: CFLAGS/CXXFLAGS=-Os together with --disable-optimizations
# (which stops configure appending its default `-O3 -funroll-loops ...`
# block after our flags) was the single biggest size win in Round 3
# (~-29% stripped plugin bytes). Heavy decode work lives in the system
# ffmpeg libraries, not in VLC's own glue code, so -Os costs little.
set -eu
cd "$(dirname "$0")"

exec env CFLAGS=-Os CXXFLAGS=-Os ./configure \
  --disable-optimizations \
  --prefix=/tmp/opencode/vlc-spike-install \
  --enable-qt --enable-avcodec --enable-avformat --enable-swscale \
  --enable-gnutls --enable-xcb --enable-wayland \
  --enable-pulse --enable-alsa \
  --disable-lua --disable-nls --disable-sout --disable-vlm \
  --disable-live555 --disable-dvdread --disable-dvdnav --disable-bluray \
  --disable-v4l2 --disable-screen --disable-vnc --disable-skins2 \
  --disable-ncurses --disable-upnp --disable-microdns --disable-smbclient \
  --disable-sftp --disable-nfs --disable-decklink \
  --disable-avahi --disable-udev --disable-mtp --disable-dc1394 \
  --disable-dv1394 --disable-linsys --disable-vcd --disable-libcddb \
  --disable-smb2 --disable-dsm --disable-freerdp --disable-opencv \
  --disable-notify --disable-secret --disable-kwallet --disable-dbus \
  --disable-chromecast --disable-chromaprint --disable-addonmanagermodules \
  --disable-aom --disable-dav1d --disable-vpx --disable-flac \
  --disable-vorbis --disable-tremor --disable-speex --disable-opus \
  --disable-theora --disable-oggspots --disable-faad --disable-mpg123 \
  --disable-mad --disable-shine --disable-twolame --disable-x264 \
  --disable-x26410b --disable-x265 --disable-vpl --disable-gst-decode \
  --disable-fluidsynth --disable-fluidlite --disable-zvbi \
  --disable-telx --disable-gme --disable-mod --disable-mpc --disable-sid \
  --disable-aribb25 --disable-aribsub --disable-kate --disable-tiger \
  --disable-spatialaudio --disable-svg --disable-svgdec --disable-caca \
  --disable-taglib --disable-archive --disable-dvbpsi --disable-srt \
  --disable-librist --disable-shout --disable-asdcp --disable-crystalhd \
  --disable-goom --disable-projectm --disable-vsxu --disable-jack \
  --disable-samplerate --disable-soxr --disable-sndio --disable-libva \
  --disable-vdpau --disable-ogg --disable-png --disable-jpeg
