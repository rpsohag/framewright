# Framewright

A video editor for Windows with a media bin, live preview, multitrack timeline, templates, picture effects, colour
filters, built-in music, sound effects, stickers and caption styles, and MP4 export.
Written in C++20 with Qt 6 Widgets, FFmpeg and Direct3D 11. Everything stays on your computer.

## Build and run

You need:

- Windows 10 version 1809 or newer, or Windows 11, 64-bit, with a Direct3D 11 graphics card
- **Visual Studio 2022 (17.8 or newer) or Visual Studio 2026** with the **Desktop development with C++** workload, including
  - MSVC x64/x86 build tools
  - Windows 10 or 11 SDK, 10.0.22621 or newer
  - C++ CMake tools for Windows (this brings CMake and Ninja)
- About 3 GB of disk space, and an internet connection for the first build

Developed and tested with Visual Studio 2026 (18.3, MSVC 14.50), Windows SDK 10.0.26100 on Windows 11. Other versions in
the list should work but have not been tried.

In any PowerShell window, in this folder:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Run
```

The first run downloads Qt and FFmpeg into `third_party\` (about 125 MB; nothing is installed system-wide), then builds
and starts the program. Afterwards it is `build\release\bin\Framewright.exe`.

| Command | What it does |
|---|---|
| `scripts\build.ps1` | Build |
| `scripts\build.ps1 -Test` | Build and run all tests |
| `scripts\build.ps1 -Preset debug` | Build without optimisation, in `build\debug` |
| `scripts\build.ps1 -Preset asan` | Build with AddressSanitizer |
| `scripts\setup-deps.ps1 -Force` | Download Qt and FFmpeg again |
| `scripts\package.ps1` | Make a zip in `dist\` that runs on other computers |

To work in an IDE, run `scripts\setup-deps.ps1` once and open this folder in Visual Studio, which reads
`CMakePresets.json`. From a *x64 Native Tools* prompt, `cmake --preset release` and `cmake --build --preset release` work too.

## Using it

1. Drop files on the window or press **Import** (Ctrl+I).
2. Double-click media to add it to the end of the timeline, or drag it to the place you want. Dropping it above or below
   all tracks makes a new track.
3. Or let a template do the work: open **Templates** for 26 ready-made videos in 7 categories, such as travel diary, happy
   birthday, new product, film trailer and merry Christmas. Rest the mouse on one to see it move, and click it to choose
   your pictures and videos. They are shown in the order you click them. You can also change the words, shape, pace
   and music, show pictures whole instead of filling the frame, and keep the sound of your videos. The result is on the
   timeline as ordinary clips, so everything can still be changed, and one Undo removes it. If there is something on the
   timeline already, the template goes after it.
4. Drag clips to move them and drag their edges to trim. Drag the picture in the preview to reposition it, and its
   corners to resize it. **Crop** on the right cuts off its sides, for example black bars. For a
   video or picture in front of a green or blue screen, put it on a track above the new background and tick **Remove a
   background colour** under Green screen. The colour is found automatically; the pipette picks another one.
   **Speed** makes a clip faster or slower, from 0.1× to 10×, also with a right-click on the timeline. Voices keep their pitch,
   and the clips after it on the track move along.
   To animate a clip, press the diamond next to **Keyframes** (Ctrl+K), move the playhead, and change its position, size,
   rotation or opacity: it moves from one keyframe to the next. Drag the diamonds on the clip to change the times.
   To speak over the video, open **Audio** and press **Record voice-over**: the video plays from the playhead while you talk, and
   your voice lands on an audio track in time with the picture. Recordings are kept in your Music folder, under Framewright.
   To cut the pauses out of a talk, choose **Clip > Remove silent parts** or its button above the timeline: it marks them,
   lets you set what counts as silence, and removes them from all tracks together, so sound, pictures and texts stay in step.
5. Drag a transition to a cut, or click one to add it at the cut nearest the playhead. Transitions sit in their own row
   above the clips. Drag a block to any time over the clips and drag its edges to change its length. It snaps to cuts and
   the playhead; hold Alt to place it freely. Over a cut it blends the two clips, inside a clip it plays as an effect, and
   at the end of the last clip it leads out to black. Fades and wipes need two different pictures, so inside a clip use
   kinds such as Glitch, Flash, Blur or Spin.
6. Open **Audio** on the left for music and sound effects. Click one to listen, press + to add it at the playhead, or drag it
   to the timeline. **Import your own audio** takes MP3, WAV, M4A, FLAC and other files.
7. Select a clip with sound to edit it on the right: volume, fades, balance and equalizer. **Denoise** takes out steady
   background noise such as hiss, fans and hum; about 50% is a good start. **Normalize** sets the volume for
   you, and **Lower under other sound** keeps background music out of the way of speech. On the timeline, drag the white
   dots at the ends of a clip to fade its sound in and out.
8. Open **Stickers** for 93 pictures in 10 categories: emoji, love, arrows and marks, social, words, shop and sale, party,
   nature, food and animals. Pick a category or search, then click one to put it over the video at the playhead, or drag it
   to the place you want on the picture. Drag it in the preview to move it and its corners to resize it; rotation and
   opacity are on the right. For stickers of your own, import PNG files with a transparent background.
9. Open **Effects** for 73 picture effects in 8 categories: retro (such as aged film grain and old TV), movement (cube
   pop, slow wobble), light (lens flash, neon beam fan), love (heart zoom, red blooms), grids and shapes (grid circus 2,
   pixel splinter), party and seasons (party confetti, frosty snow), frames and art (phone 3x, polaroid fan) and fantasy
   (planet rings, glow wings). Pick a category or search, and rest the mouse on one to see it move. Click it to add it
   at the playhead, or drag it to any time over the clips. Effects sit in their own row above the clips, like
   transitions: drag a block to move it and its edges to make it longer or shorter, also across cuts. Select it to
   change its kind, strength and length on the right; Delete removes it. Each track has room for one effect at a time.
   Clicking or dropping another one in the same place changes its kind.
10. Open **Filters** for 22 ready-made looks: natural, film, warm and cool, mood, black and white. Click one to give it to the
   selected clips or the one at the playhead, or drag it to a clip; click it again to remove it. **Import LUT** uses the
   colours from a .cube file. The strength is on the right, with brightness, contrast and saturation.
11. Open **Captions** for 27 styles in 6 categories: basic, word by word, bold and social, glow, playful and elegant. Click one
   to add a caption at the playhead and type its words on the right, or drag it to the timeline or the picture. In the
   word-by-word styles the words light up, appear or change one after another, sharing the time of the caption. For many
   captions at once, **Paste text** makes one for each line you write, and **Import** reads subtitle files (SRT and VTT).
   **Captions from speech** writes down what is said, on your own computer and in about 90 languages; it downloads what it needs
   the first time (from 65 MB). **Export** saves them as a subtitle file, for example for YouTube; the export window can do the same next to the video.
   With captions selected, a click on another style changes them and keeps the words. Outline, glow, animation and colours
   are on the right, and **Apply to all captions** gives the others the same look and place.
12. To watch the video on its own, press F11 or the full screen button above the preview; Esc goes back to the editor.
   Shift+F11 opens it in a separate window, for example on a second monitor, while you keep editing. Double-click the video
   or press F11 there to switch between window and full screen. The picture always keeps its shape.
13. Press **Export** (Ctrl+E).

| Key | Action | Key | Action |
|---|---|---|---|
| Space or K | Play or pause | S or Ctrl+B | Split at the playhead |
| Left, Right | One frame back or forward | Q, W | Trim start or end to the playhead |
| Shift+Left, Shift+Right | One second back or forward | Delete | Delete |
| Home, End | Go to start or end | Shift+Delete | Delete and close the gap |
| T | Add text | N | Snapping on or off (hold Alt to ignore it) |
| Ctrl+K | Add or remove a keyframe | Ctrl+Left, Ctrl+Right | Go to the previous or next keyframe |
| F11 | Play full screen | Shift+F11 | Open the video in its own window |
| Ctrl+wheel | Zoom the timeline | Shift+wheel | Scroll the timeline |

F1 shows the list in the program. Projects are backed up automatically while you work. After a crash, Framewright offers
to restore them on the next start.

## Limits

- **Not available:** animated stickers, echo removal, and nested sequences. The program does not show buttons for them.
- Export is H.264 video with AAC audio in MP4, 8-bit standard dynamic range. HDR footage is converted with a simple tone
  curve that has not been checked against reference footage.
- Automatic export tries the encoders of NVIDIA, Intel and AMD graphics cards, then Media Foundation, then software. Only
  Intel and software have been tested on real hardware.
- Several layers of 4K video may drop frames in the preview. **View > Smooth preview of large videos** helps: it makes small
  copies of videos larger than full HD in the background and shows those instead. Exports always use the original files.
- The program is not code-signed, so Windows SmartScreen may warn when you run it on another computer.

## Where data is kept

| What | Where |
|---|---|
| Projects | Where you save them, as `.fwproj` ([format](docs/project-format.md)) |
| Logs, backups, thumbnail and metadata database | `%LOCALAPPDATA%\Framewright` (Help > Open log folder) |
| Built-in sounds, made the first time you play or use one | `%LOCALAPPDATA%\Framewright\sounds` (about 100 MB if you use them all; can be deleted, and is made again when needed) |
| Built-in stickers, made the first time you use one | `%LOCALAPPDATA%\Framewright\stickers` (can be deleted, and is made again when needed) |
| Voice-over recordings | `Framewright` in your Music folder |
| Small copies of large videos, if smooth preview is on | `%LOCALAPPDATA%\Framewright\proxies` (removed 30 days after their last use; can be deleted, and are made again when needed) |
| Speech recognizer and its languages, after you first use captions from speech | `%LOCALAPPDATA%\Framewright\speech` (can be deleted, and is downloaded again when needed) |
| Window layout and preferences | `HKEY_CURRENT_USER\Software\Framewright` |

Your media files are never changed.

## Code layout

| Folder | Contents | Depends on |
|---|---|---|
| `src/core` | Project model, file format, undo history, autosave, SQLite library, logging | Qt Core, SQL |
| `src/timeline` | Edit operations as plain functions on the model: move, trim, split, snap. Also the built-in templates | core |
| `src/sounds` | The built-in music and sound effects, and the small synthesizer that makes them | core |
| `src/stickers` | The built-in stickers: their drawings, and the white edge and shadow around them | core, Qt Svg |
| `src/media` | The only code that calls FFmpeg for reading: probing, decoding, thumbnails, waveforms, plus the background import service | FFmpeg |
| `src/render` | Direct3D 11 compositor, text, transitions, effects, audio mixer. Shared by preview and export, so they match | media |
| `src/preview` | Playback clock and thread, WASAPI sound | render |
| `src/export` | Encoding on a background thread | render, FFmpeg |
| `src/ui` | Windows, panels and the timeline view | everything above |
| `tests` | Unit, rendering, export and UI tests | |

Every edit makes a new version of the project value. Undo keeps earlier versions, and playback and export read an
unchanging snapshot, so they never wait for the interface. Probing, thumbnails, playback and export all run off the UI
thread.

The tests create their own media with FFmpeg, need a graphics card, and briefly open windows.

## FFmpeg and Qt: how they get here, and licences

`scripts/setup-deps.ps1` downloads official Qt 6.8.3 binaries (checked against hashes from download.qt.io) and the
**LGPL shared** build of FFmpeg 8.1 from [BtbN/FFmpeg-Builds](https://github.com/BtbN/FFmpeg-Builds) (checked against its
published SHA-256). The build copies the DLLs next to the program. The FFmpeg download is the newest 8.1 build at that
moment; for reproducible releases, keep a copy of the zip you shipped.

If you distribute Framewright:

- Qt and FFmpeg are used under **LGPL version 3**. Keep them as separate DLLs that users can replace, include the licence
  texts and [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) (`package.ps1` does this), and make the exact Qt and FFmpeg
  source code you shipped available.
- Do not swap in a GPL build of FFmpeg (one with x264 or x265) unless you release Framewright under the GPL too.
- **H.264 and AAC are covered by patents** in some countries. The LGPL gives no patent licence, and Cisco's paid-up
  OpenH264 licence only covers the binary downloaded from Cisco, not the copy inside this FFmpeg build. Get advice before
  distributing commercially.
- Framewright's own code has no licence yet. Choose one before publishing it.
