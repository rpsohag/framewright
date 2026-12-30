# Third-party components

Framewright uses these libraries as separate, replaceable DLLs. They keep their own licences.

| Component | Version | Licence | Source |
|---|---|---|---|
| Qt (Core, Gui, Widgets, SVG, SQL) | 6.8.3 | LGPL-3.0 | https://download.qt.io/official_releases/qt/6.8/6.8.3/ |
| FFmpeg (libavcodec, libavformat, libavutil, libswscale, libswresample) | 8.1, LGPL build | LGPL-3.0 | https://ffmpeg.org and https://github.com/BtbN/FFmpeg-Builds |
| SQLite (inside Qt's SQLite driver) | as bundled with Qt 6.8.3 | Public domain | https://sqlite.org |
| Microsoft Visual C++ runtime | from Visual Studio | Microsoft redistributable terms | included only in packages |

Captions from speech use two more components. They are not part of the program or its packages: they are downloaded when that
feature is first used, checked against known SHA-256 values, and kept in `%LOCALAPPDATA%\Framewright\speech`.

| Component | Version | Licence | Source |
|---|---|---|---|
| whisper.cpp (run as a separate program) | b5907 | MIT, copyright The ggml authors | https://github.com/ggml-org/whisper.cpp |
| Whisper models by OpenAI, converted for whisper.cpp | base, small, large-v3-turbo | MIT, copyright OpenAI | https://huggingface.co/ggerganov/whisper.cpp |

The built-in music and sound effects are not third-party material: `src/sounds` synthesizes them, without recordings or
samples. Nor are the built-in stickers: they were drawn for this program in `src/stickers`. Their lettering uses the Segoe
UI font installed with Windows; the font itself is not included.

The FFmpeg build contains further libraries, for example OpenH264 (BSD-2-Clause, copyright Cisco Systems), dav1d
(BSD-2-Clause), libvpx (BSD-3-Clause), Opus (BSD-3-Clause) and LAME (LGPL). It was configured without
`--enable-gpl` and `--enable-nonfree`, so x264 and x265 are not included. Run `ffmpeg -version` from
`third_party/ffmpeg/bin` to see the exact configuration.

`LGPL-3.0.txt` and `GPL-3.0.txt` (which the LGPL refers to) are included in every package.
You may replace the Qt and FFmpeg DLLs with your own compatible builds.
