# playr minimal-profile pruning audit (Phase 2)

Fork: VLC `3.0.x` @ `9101544` (reports 3.0.25) + playr search panel
`3756a70`, branch `playr/minimal-profile`. Final recipe:
[`playr-configure.sh`](playr-configure.sh) (regrouped, flag set identical
to the Round 3 command actually built and verified). No source changes
were needed for pruning; this doc and the script are the only commits.

## Counting / measuring method (exact)

- **Module count**: distinct first-column names in `vlc --list` output
  (`./vlc --list` in the build tree; `/usr/bin/vlc --list` for stock).
  The raw line count is also reported (one module can appear several
  times, e.g. `qt` ×3). Spike baseline used the same distinct-name
  method: 324 fork / 314 stock.
- **Plugin count**: `find modules -name '*.so'` in the build tree
  (stock: `find /usr/lib/vlc/plugins -name '*.so'`).
- **Stripped size**: each plugin `.so` copied to `/tmp/opencode/strip-*`
  and `strip`ped there (build tree never stripped in place), summed.
  Core sizes likewise measured on copies of `libvlccore.so.9.0.1` /
  `libvlc.so.5.6.1`. `./vlc` size is `bin/vlc-static`.

## Per-round measurements

| Build | Distinct modules (`--list` lines) | Plugin `.so` | Stripped plugins | `libvlccore` stripped | `libvlc` stripped | Qt plugin stripped | `bin/vlc-static` |
|---|---|---|---|---|---|---|---|
| Fork before (Phase 1 profile) | 324 (420) | 329 | 14,850,288 B (14.16 MiB) | 1,085,824 B | 155,256 B | 4,015,872 B | 46,344 B |
| Round 1: long-tail `--disable-*` (see script) | 275 (350) | 279 | 13,568,240 B (−8.6%) | 1,081,664 B | 155,256 B | 4,015,872 B | 46,296 B |
| Round 2: + `--disable-libva/-vdpau/-ogg/-png/-jpeg/-libxml2` | 258 (324) | 261 | 13,019,960 B (−12.3% cum.) | 1,081,664 B | 155,256 B | 4,015,872 B | 46,296 B |
| **Round 3 (final): Round 2 − libxml2, + `CFLAGS/CXXFLAGS=-Os --disable-optimizations`** | **259 (326)** | **262** | **9,192,728 B (−38.1% cum.)** | **782,688 B** | **118,408 B** | **2,935,904 B** | **18,824 B** |
| Stock system VLC 3.0.24 (recounted) | 314 (444) | 331 | 14,385,920 B | 1,145,584 B (as shipped) | 165,920 B (as shipped) | — | 14,496 B (`/usr/bin/vlc`) |

Total stripped footprint (plugins + libvlccore + libvlc):
fork-before 16,091,368 B → final 10,093,824 B (**−37.3%**);
stock 15,697,424 B → final (**−35.7% vs stock**).
Plugin-only vs stock: 9,192,728 vs 14,385,920 B (**−36.1%**).
The spike's Baselines were quoted coarsely as 324/314 modules,
329/334 plugins, “15M” stripped for both; recounting stock with the
method above gives 331 plugin files (the 334 figure appears to use a
slightly different root/count). Comparisons above use the recount.

What each round bought:

- **Round 1 −1,282,048 B (−50 plugins, −49 distinct modules).** The
  external-library long tail. Largest single contributors were still
  small (~20–100 KiB stripped each); the win is breadth, not one file.
  Removed: `access_jack access_mtp access_srt aom archive avahi caca
  cdda dav1d dbus dbus_screensaver dc1394 dv1394 faad fluidsynth
  fsstorage gme gstdecode jack kwallet linsys_* mod mpc mpg123 mtp
  notify oggspots opus qsv rist samplerate secret sndio soxr speex
  speex_resampler svg svgdec taglib telx theora twolame udev vcd
  vorbis vorepository vpx zvbi`. (`qsv` is the VPL plugin;
  `--disable-vpl` removed it. `cdda` fell with `--disable-vcd`;
  `dbus_screensaver`+`dbus` with `--disable-dbus`; `fsstorage`+
  `vorepository` with `--disable-addonmanagermodules`.)
- **Round 2 −548,280 B (−18 plugins).** Hardware-video and redundant
  native paths: `vaapi vaapi_drm vaapi_filters glconv_vaapi_*
  vdpau_*（6) glconv_vdpau ogg png jpeg xml`. Ogg/PNG playback was
  then verified to fall back to `avformat`+`avcodec` (see Verification).
  `--disable-libxml2` caused a per-run `main xml reader error: XML
  reader not found` (XSPF/media-library parsing) for a ~24 KiB saving —
  **reverted in Round 3**.
- **Round 3 −3,827,232 B net (−29.4% vs Round 2) — the biggest lever.**
  `xml` module restored (+1 plugin) and `CFLAGS=-Os CXXFLAGS=-Os` with
  `--disable-optimizations` (stops configure appending
  `-O3 -funroll-loops …` after our flags; resulting `CFLAGS` in
  `config.status` begins `-Os -fdata-sections …`). Qt plugin alone
  shrank 4,015,872 → 2,935,904 B. Decode heavy lifting stays in the
  system ffmpeg libraries; VLC's own glue is what shrank. Performance
  was not benchmarked — playback verified only (below).

Several Round 1 flags were no-ops on this machine because the dev
library was absent or the module is unconditional (e.g.
`--disable-goom/-projectm/-vsxu/-opencv/-freerdp/-crystalhd/-sid/
-aribb25/-kate/-tiger/-spatialaudio/-mad/-shine`: not built before or
after). They are kept in the recipe so the profile is reproducible on
machines where those libraries exist. `--disable-flac` likewise did
**not** remove `flac`/`flacsys` (decoder/demuxer built unconditionally)
— see “kept, unconditional” below.

## Inventory: fork-before vs stock

Fork-before had 35 module names stock lacks (auto-detected extras on
this dev machine: `aom avahi caca cdda dc1394 dv1394 fluidsynth
freetype access_jack access_mtp access_srt glspectrum gme gstdecode
jack kwallet libass linsys_* mod mpc mtp notify qsv remoteosd
samplerate secret sndio soxr svg svgdec udev visual xcb_screen zvbi`)
and lacked 25 stock names (mostly the sout/lua/rtsp chain stock ships:
`lua stream_out_* access_output_* mux_ogg rtsp …`, already disabled by
the spike profile). After Round 3 the fork has only 6 names stock
lacks — `freetype libass` (deliberate subtitle keeps; Arch stock routes
subs through its own stack), `glspectrum visual remoteosd xcb_screen`
(unconditional, below) — and lacks 61 stock names.

## Audit table

### Must-keep — deliberately enabled and verified present

| Area | Modules | Why |
|---|---|---|
| Qt GUI + playr panel | `qt` | The product surface; panel verified on Wayland (Round 3 build). |
| Core / playlist | `core playlist folder directory mediadirs`, `logger/syslog/console`, `stats`, `record`, `export`, `chain` | libvlccore runtime; playlist parsing (incl. XSPF via restored `xml`), logging, recording. (Addon-manager `fsstorage` was dropped; core `folder/directory` access remains.) |
| Decode/demux (system ffmpeg) | `avcodec avformat swscale`, packetizers (`h264 hevc mpeg4video mpeg4audio mpegvideo vc1 av1 dirac mlp …`), native demuxers `mkv mp4 avi asf es ps …` | Primary playback path for local files and playr's http serve transport. Native `mkv`/`mp4` demuxers kept (3rd/4th-largest plugins) for seekability/streaming fidelity; `avformat` is the fallback (verified for http, ogg, png). |
| Access | `file filesystem http access(https via gnutls) gnutls tcp udp rtp sap ftp sdp attachment` | Local files + http(s) streams are the playr transport. (Compressed-file `archive` dropped Round 1.) |
| Video out | `wl_shm wl_shell xdg_shell xdg egl_wl xcb_x11 xcb_xv xcb_window gl glx egl_x11 glconv_* yuv vmem dummy` | Wayland + X11 outputs per plan. |
| Audio out/in | `pulse pulsesrc alsa access_alsa` | Desktop audio on this target. |
| Subtitles/text | `freetype libass subsdec subtitle cc dvbsub spudec ttml webvtt stl substx3g textst subsdelay subsusf cvdsub svcdsub scte18 scte27` | Text subtitle rendering kept intact (freetype + libass renderers). |
| Hotkeys/interface | `hotkeys gestures oldrc motion xcb_hotkeys xcb_apps` | Keyboard control; `oldrc` is the RC interface the Lua-era tooling targeted. |

### Dropped — configure-switchable (65 distinct names vs fork-before; flag → loss)

| Group | Flags | Modules removed | Known loss |
|---|---|---|---|
| Scripting/streaming (spike profile, retained) | `--disable-lua/-sout/-vlm/-live555` | `lua`, sout chain, `rtsp` stack | **Lua tradeoff (explicit):** stock's Lua extension/host paths are gone, incl. the Phase-B Lua MVP route on this binary. Accepted because the native Qt panel (Phase 1) replaces the extension need — it talks to `playr` via the same subprocess contract. Also: no VLC-side streaming/transcoding, no RTSP via live555 (`avformat` can still demux some rtsp). |
| Disc/capture input | `--disable-dvdread/-dvdnav/-bluray/-v4l2/-screen/-vnc/-decklink/-dc1394/-dv1394/-linsys/-vcd/-libcddb` | `dvdread dvdnav bluray v4l2 screen vnc dc1394 dv1394 linsys_* vcd cdda` | No DVD/BD menus or playback, no VCD/CD-DA, no webcam/screen/VNC/DeckLink/FireWire/SDI capture. (XCB screen capture remains — unconditional, below.) |
| Remote filesystems/services | `--disable-smbclient/-sftp/-nfs/-smb2/-dsm/-upnp/-microdns/-avahi/-udev/-mtp` | `smb sftp nfs upnp microdns avahi udev mtp access_mtp` | No SMB/NFS/SFTP shares, no UPnP/mDNS/avahi discovery, no MTP devices. |
| Interfaces/notifications | `--disable-skins2/-ncurses/-notify/-secret/-kwallet/-dbus/-addonmanagermodules` | `skins2 ncurses notify secret kwallet dbus dbus_screensaver fsstorage vorepository` | No skins, no ncurses UI, no desktop notifications, no libsecret/kwallet credential store (http auth prompts lose their keystore), no D-Bus/MPRIS interface, no addon-manager modules. **Screensaver:** `dbus_screensaver` gone via `--disable-dbus`, but `xdg_screensaver` remains (gated by XCB, which is must-keep) — inhibition is reduced, not eliminated, without source edits. |
| Redundant native codecs (ffmpeg covers these) | `--disable-aom/-dav1d/-vpx/-flac/-vorbis/-tremor/-speex/-opus/-theora/-oggspots/-faad/-mpg123/-mad/-shine/-twolame/-x264/-x26410b/-x265/-gst-decode/-fluidsynth/-fluidlite` | `aom dav1d vpx vorbis opus speex speex_resampler theora oggspots faad mpg123 twolame gstdecode fluidsynth` (+encoders) | No native AV1/VP8-9/Opus/Vorbis/Theora/FLAC-codec plugins and no x264/x265 *encoding* — decode/demux of those formats still works through `avcodec`/`avformat`. No GStreamer-decode path, no MIDI synth (fluid). The unconditional `a52`/`dts` names remain in the module list; the liba52 plugin was already off by default. |
| Native demux/codec long tail | `--disable-ogg/-png/-jpeg/-gme/-mod/-mpc/-sid/-dvbpsi/-aribb25/-aribsub/-kate/-tiger/-spatialaudio/-telx/-zvbi` | `ogg png jpeg gme mod mpc telx zvbi` (+dvbpsi-dependent) | No native Ogg demuxer (**verified:** ogg falls back to avformat+avcodec), no native PNG/JPEG codec (**verified:** `image` demuxer + avcodec), no tracker/game-music (mod/mpc/gme/sid), no teletext/VBI (`zvbi`/`telx`), no ARIB/Kate/Tiger, no spatial-audio mixer plugin. |
| Hardware video | `--disable-libva/-vdpau/-vpl` | `vaapi vaapi_drm vaapi_filters glconv_vaapi_* vdpau_* glconv_vdpau qsv` | **No VA-API/VDPAU/QSV hardware decode surfaces** — software decode via avcodec only. Probably the most user-visible loss on low-power hardware; revisit if panel users report CPU saturation. |
| Metadata/misc access | `--disable-taglib/-archive/-srt/-librist/-shout/-asdcp/-crystalhd/-chromecast/-chromaprint` | `taglib archive access_srt rist access_output_*` (sout already off) | No TagLib metadata writing/reading (avformat still parses tags for display in most containers), no compressed-archive browsing, no SRT/RIST/shout streaming I/O, no Chromecast, no chromaprint fingerprinting (builtin `fingerprinter` module remains). |
| Skins/visuals/audio extras | `--disable-caca/-svg/-svgdec/-goom/-projectm/-vsxu/-jack/-samplerate/-soxr/-sndio` | `caca svg svgdec jack access_jack samplerate soxr sndio` | No ASCII-art video, no SVG rendering/decoding (cover-art via avcodec unaffected for raster formats), no projectM/goom/vsxu visualizers (no-ops here — deps absent), no JACK audio, no libsamplerate/soxr resamplers, no sndio. |
| Locale | `--disable-nls` (spike profile) | — | UI is English-only in the fork (translations not built). |

### Kept, but unconditional (no configure switch — removing needs source/Makefile edits, out of scope)

These survive every `--disable-*` above and are the floor of this
profile unless a later phase edits module `Makefile.am`s:
`visual glspectrum` (visualization), `remoteosd`, `dtv` (DVB input,
gated only by kernel headers), `xcb_screen` (XCB screen capture, gated
by XCB), `flac flacsys` (FLAC codec/demuxer), `a52 dts` packetizers,
`access_mms rtp sap satip`, the long tail of built-in video/audio
filters (`adjust blend deinterlace puzzle rotate sepia …`), chroma
converters (`i420_* yuy2_* …`), and `fingerprinter`. Stock-only names
this fork still ships are exactly the first four of these plus the
deliberate `freetype`/`libass`.

## Verification (final Round 3 build)

Fixtures: ffmpeg-generated 2 s clips in `/tmp/opencode/fixtures/`
(`tiny.mp4` x264/aac, `tiny.ogg` theora/vorbis, `frame.png`), served
over `python3 -m http.server` on 127.0.0.1:18765 (no Range support).

| Check | Result |
|---|---|
| Local mp4, dummy vout/aout, `--play-and-exit` | **Pass** — exit 0, `main playlist: end of playlist, exiting`, no xml-reader error. |
| Local ogg (theora/vorbis) | **Pass** — `-vv` shows `avformat` demux + `avcodec` decode (native ogg/vorbis/opus/theora dropped). |
| PNG image | **Pass** — `image` demuxer + `avcodec` (`rawvideo` pass-through), exit 0. |
| HTTP mp4 (`http://127.0.0.1:18765/tiny.mp4`) | **Pass** — exit 0; `-vv` shows `access` (http) + `avformat` demux. Note: python's server lacks Range, so the native mp4 demuxer logs `no moov before mdat and the stream is not seekable` and avformat handles it — pre-existing fallback behaviour, not a pruning regression. |
| Offscreen Qt (`QT_QPA_PLATFORM=offscreen -I qt --play-and-exit tiny.mp4`) | **Pass** — exit 0. Expected noise: `Unable to load extensions module` (lua off, by design) and offscreen video-converter failures (no real vout offscreen). No Phase-1-style exit segfault observed in this offscreen run. |
| Wayland GUI + playr panel | **Pass** — launched `./vlc -I qt` with `PLAYR_BIN=/home/playground/Projects/playr/target/debug/playr`, focused via `hl.dsp.focus({window=…})`, opened Tools → playr Search with `hl.dispatch(hl.dsp.send_shortcut({mods="CTRL", key="K", window="class:vlc"}))` (note: bare `hl.dsp.send_shortcut(...)` in `hyprctl eval` only *creates* a dispatcher — it must be wrapped in `hl.dispatch(...)`, and the window selector wants `class:vlc`, not the raw address). Screenshot `/tmp/opencode/playr-vlc-pruned-panel.png` (read back) shows the panel rendering: search field, Quality=Auto, Season/Episode fields, Play/Next episode/Continue buttons, History list with an entry loaded (`Sintel · —`) — i.e. the backend subprocess path works on the pruned build. Search-playback click-through was proven in Phase 1 and not re-exercised. |

Not verified: real-hardware decode quality (no VA-API any more),
subtitle *rendering* pixels (modules present and linked; dummy-vout
runs cannot show them), encoding/transcoding (encoders/sout removed by
design), DVD/BD/capture paths (removed by design), performance under
`-Os` (no benchmark), clean-exit behaviour of the Wayland GUI process
(it was terminated after the screenshot; the offscreen run exited 0).

## Regressions found during pruning rounds

1. `--disable-libxml2` (Round 2): every run logged `main xml reader
   error: XML reader not found` and XSPF media-library attachment
   failed. Reverted in Round 3 (cost: +1 plugin, ~24 KiB at `-O2`).
2. `--disable-dbus` also removes the MPRIS/D-Bus control interface, not
   just `dbus_screensaver` — accepted (panel does not need it; Qt launch
   and panel verified without it), recorded here because it is broader
   than “screensaver” alone.
3. The Qt log line `qt interface error: Unable to load extensions
   module` appears on every GUI launch (lua disabled). Cosmetic; the
   native panel is the replacement path.
4. No build breakage in any round: all three configure+`make -j12`
   cycles exited 0 first try. No flag had to be reverted for breaking
   the build or the panel.

## Bottom line

**Win, and material:** 259 vs 314 distinct modules (−17.5%), 262 vs
331 plugin files (−20.8%), 9.19 MB vs 14.39 MB stripped plugins
(−36.1%), 10.09 MB vs 15.70 MB total stripped footprint (−35.7%)
against stock — with local + HTTP playback, offscreen Qt, and the
Wayland playr panel all verified on the final build. Roughly 2/3 of
the byte win came from `-Os` (Round 3), 1/3 from dropping ~65 modules
(Rounds 1–2). The remaining floor is dominated by the Qt plugin
(2.94 MB stripped), `adaptive` (~0.51 MB), and the native `mkv`/`mp4`
demuxers — all deliberate keeps.
