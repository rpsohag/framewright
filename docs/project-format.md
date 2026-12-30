# Project file format (`.fwproj`), version 2

UTF-8 JSON. Written atomically: a failed save never damages the existing file. Media is referenced, never embedded or
changed. All times are integer **microseconds**.

```jsonc
{
  "format": "framewright-project",
  "formatVersion": 2,
  "id": "…", "name": "Holiday",
  "canvas": { "width": 1920, "height": 1080, "fpsNum": 30000, "fpsDen": 1001 },
  "assets": [{
    "id": "…", "path": "D:/Clips/beach.mp4",
    "relativePath": "../Clips/beach.mp4",      // tried when `path` is gone; absent across drives
    "name": "beach.mp4", "kind": "video",       // video | audio | image
    "duration": 6000000, "width": 1920, "height": 1080, "fps": 29.97, "hasAudio": true,
    "videoCodec": "h264", "audioCodec": "aac", "sampleRate": 48000, "channels": 2,
    "fileSize": 123456, "modified": 1700000000000   // ms since 1970
  }],
  "tracks": [{                                  // video tracks first, topmost first; then audio tracks
    "id": "…", "kind": "video", "muted": false, "hidden": false, "locked": false,
    "clips": [{
      "id": "…", "type": "media", "assetId": "…",
      "start": 0, "duration": 4000000, "sourceIn": 500000,
      "transform": { "x": 0, "y": 0, "scale": 1, "rotation": 0, "opacity": 1 },  // x, y: fraction of the canvas from its centre
      "crop": { "left": 0.1, "top": 0, "right": 0, "bottom": 0 },                 // optional; shares of the picture, opposite sides up to 0.95
      "key": { "on": true, "color": "#00b140", "range": 0.4, "softness": 0.8, "spill": 1 }, // optional; the colour that becomes transparent
      "filter": { "id": "tealOrange", "amount": 1 },                               // optional; see below
      "speed": 2,                                                              // optional, 0.1 to 10; the clip shows `duration` × `speed` of the file
      "adjust": { "brightness": 0, "contrast": 0, "saturation": 0 },             // -1 to 1
      "audio": { "volume": 1, "muted": false, "fadeIn": 0, "fadeOut": 0,          // volume 0 to 4
                 "balance": 0, "bass": 0, "voice": 0, "treble": 0,                // balance -1 to 1; the others -12 to 12 dB
                 "denoise": 0,                                                    // removal of steady noise, 0 to 1
                 "duck": false },                                                 // lowered while other clips have sound
      "effects": [{                                                                 // optional
        "id": "…", "type": "oldTv", "amount": 0.7,                                  // amount 0 to 1
        "offset": 1000000, "duration": 3000000                                      // from the clip's start; may be negative
      }],
      "transitions": [{                                                             // optional
        "id": "…", "type": "dissolve",
        "offset": -250000, "duration": 500000                                       // from the clip's start; may be negative
      }]
    }]
  }]
}
```

Transition types: `dissolve`, `fadeBlack`, `fadeWhite`, `flash`, `blur`, `pushLeft`, `pushRight`, `pushUp`, `pushDown`,
`cover`, `reveal`, `zoom`, `whipPan`, `spin`, `wipeLeft`, `wipeRight`, `wipeUp`, `wipeDown`, `wipeDiagonal`, `clock`,
`split`, `blinds`, `iris`, `diamond`, `checker`, `glitch`, `pixelate`, `ripple`. An unknown type is read as no transition.

Effect types: `grainyCrackle`, `oldTv`, `rgbShear`, `agedFilmGrain`, `rgbShiftWrap`, `staticCopy`, `digitalScreen`,
`roadtripGrunge`, `offsetGhosting`, `securityScan`, `cameraWiggle`, `rocketAscent`, `nextPage`, `cubePop`,
`circleShock`, `parallaxShake`, `blueSliceWhip`, `silkGlide`, `slowWobble`, `cubeRevolve`, `flameShockwave`,
`bokehFlash`, `lensFlash`, `lensOrbs`, `goldDustFade`, `snowBokehGlow`, `pinkGlowBurst`, `prismRingExpand`,
`laserGridScan`, `bokehLight`, `neonBeamFan`, `blueBeamSlide`, `radialSparkles`, `pinkParticleGlow`, `heatedFlash`,
`heartDrift`, `heartPattern`, `heartZoom`, `loveSpam`, `heartShower`, `heartPortal`, `heartsScatter`, `heartMerge`,
`redBlooms`, `gridCircus`, `gridGlitch`, `gridBlinks`, `gridShear`, `fourPieces`, `pentagonTurn`, `diamondUnfold`,
`pixelSplinter`, `partyConfetti`, `discoFlash`, `candyFall`, `pumpkinFloat`, `frostySnow`, `santaDoodles`,
`phoneTriple`, `polaroidFan`, `polaroidSway`, `scribbleOver`, `stainedGlassGlow`, `pinkPaperPop`, `redLacquer`,
`beastMorph`, `mushroom`, `portraitMelt`, `skullAltar`, `inkEye`, `planetRings`, `glowWings`, `redNight`. Unknown types
are left out when reading. Effects lie over the clips of a video track, but not over each other, and may go across
cuts. Each is stored with the clip that it covers most of. An effect without a `duration` comes from an earlier build
and is for the whole clip; only the first of those is read.

Filters: `clear`, `vivid`, `soft`, `bright`, `tealOrange`, `goldenFilm`, `coolFilm`, `faded`, `matte`, `sunset`, `honey`,
`rose`, `ice`, `sea`, `moonlight`, `matrix`, `neon`, `bleak`, `mono`, `noir`, `silver`, `sepia`. A LUT file has a `path` that
ends in `.cube`, and a `relativePath` like assets, instead of an `id`. If it is missing, the clip is shown without it.

A clip on a video track may have `keyframes`, sorted by `offset`: `{ "offset", "x", "y", "scale", "rotation", "opacity", "smooth" }`.
The offset is in microseconds from the start of the clip and may lie outside it. If there are any, they are used instead of
`transform`, with even movement in between, or gentle starts and stops where `smooth` is true.

Transitions may lie anywhere over the clips of a video track, but not over each other. One that touches a cut is stored
with the clip after the cut and has an `offset` of 0 or less; it blends the clip before the cut into the clip after it.
Any other is stored with the clip it lies in. If it reaches the end of a clip that nothing follows, it blends to nothing.

Clips with `"type": "text"` have a `text` object instead of `assetId`, `sourceIn`, `adjust` and `audio`:
`content`, `family`, `size` (pixels on a canvas whose shorter side is 1080), `color` and `backgroundColor` (`#AARRGGBB`), `bold`,
`italic`, `align` (`left`, `center`, `right`), `shadow`, `background`. Optional: `outline` (thickness as a share of the size, 0
to 0.2), `outlineColor`, `glow` (0 to 1), `glowColor`, `weight` (100 to 900, or 0 to go by `bold`), `capitals`, `motion`,
`accentColor` (of the current word) and `caption`, the id of the caption style that a caption began with. A text without
`caption` is not a caption.

Motions: `none`, `pop`, `highlight`, `box`, `fill`, `reveal`, `oneWord`, `type`. An unknown one is read as `none`. In all but
the first two, the words of the text share the duration of the clip, longer words getting more of it.

## Versions

- **2**: `transitions` as described above.
- **1**: a clip could have one `"transition": {"type", "duration"}`, always at its start. Still read.

## Rules for readers

- A file with a higher `formatVersion` is refused with a message asking to update the program.
- Unknown keys are ignored; missing keys get defaults; numbers are clamped to their valid range.
- Clips on one track must not overlap. Overlapping or empty clips are dropped, and the drop is logged.
- An asset in a `Framewright/sounds` or `Framewright/stickers` folder is a built-in sound or sticker. If it is missing, it is
  made again on this computer.
- An asset whose file is missing stays in the project and is marked offline until it is found or relinked.

When changing the format incompatibly, raise `kFormatVersion` in `src/core/ProjectFile.h` and add a migration step in
`ProjectFile::fromJson`.
