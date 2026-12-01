# Vidpump

Videos in, **H.264 + AAC** out, so Jellyfin direct-plays them in a browser
instead of making the server transcode.

Add (or drop) videos or whole folders. Each one is looked at (video codec,
bit depth, HDR, audio tracks, subtitles) and gets a verdict; Convert works
down the list, one after another. Add, Remove, Move and Clear Finished are
undoable (Ctrl+Z).

| The file | Vidpump |
|---|---|
| HEVC, AV1, VP9, 10-bit H.264... | re-encodes the video to 8-bit H.264 |
| 8-bit H.264 with DTS / AC-3 / TrueHD... | copies the video, converts only the audio |
| Already H.264 + AAC | nothing to do |
| 4K or HDR | leaves it alone (keep those as HEVC) |

The recipe: libx264 CRF 20, preset slow, every core; AAC 192k stereo / 384k
surround (AAC tracks copied); every subtitle track and attachment kept. The
result goes next to the original as `Movie.h264.mkv`, written as `.part` and
renamed only when ffmpeg finishes. Stop removes the partial file.

The queue is saved as you go and comes back when Vidpump starts again; a
desktop notification says when a batch is done.

Settings (Ctrl+,): quality and speed; beside the original or all in one
folder; **Replace the original** (off by default: when on, a finished video's
original goes to the Trash and the new file takes its name); leave out image
subtitles. Saved in `~/.config/vidpump/settings.json`.

## Build

Fedora:

```bash
sudo dnf install gtkmm4.0-devel spdlog-devel cmake gcc-c++ ninja-build
./build.sh
./build/vidpump_selftest
./build/vidpump
```

Vidpump needs an ffmpeg **with libx264**. Fedora's stock `ffmpeg-free` doesn't
have it; RPM Fusion's `ffmpeg` does:

```bash
sudo dnf swap ffmpeg-free ffmpeg --allowerasing
```

Vidpump checks at startup and says so if it's missing.

## Install

```bash
./install.sh            # ~/.local, no sudo
./install.sh --system   # /usr/local
./uninstall.sh          # removes exactly what was installed
```

It registers as an **Open With** app for videos in Files.

## Layout

- `include/model/`, `src/model/` -- GTK-free: ffprobe JSON -> MediaInfo ->
  the verdict; the ffmpeg command; progress parsing. The selftest drives all
  of it without ffmpeg.
- `src/Runner.cpp` -- ffprobe / ffmpeg as child processes on the GLib main
  loop (no threads; the window never blocks).
- `src/Shell_*.cpp` -- the window, split by category; `include/Shell.hpp` is
  the index.
- Built from the Cairn seed; the look is Rouster's.

MIT license.
