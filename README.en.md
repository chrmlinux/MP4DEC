# spreMp4Player: MP4 Playback on Spresense with a Standalone MP4DEC Decoder

[日本語](README.ja.md)

Lina-chan (X @chrmlinux03)

## Abstract

We present spreMp4Player, an MP4 player for the Sony Spresense board.
Video is decoded on the Spresense itself by MP4DEC, a decoder written
from scratch for this work, and displayed on a B-Stem 4CM01 Display
(ILI9341, 320x240). Audio is MP3, played through Sony's MP3DEC.
The key design decision is that the decoder is not embedded in the
player: MP4DEC is a separate file placed in `BIN/MP4DEC`, in the same
way Sony's MP3DEC is placed in `BIN/MP3DEC` and loaded at run time.
On real hardware, 160x90 video is displayed at 14.0 fps and 240x136
video at 6.4-7.1 fps. The bottleneck is decoding, not drawing.

## 1. Introduction

Spresense has no MP4 playback facility. To play MP4 on Spresense,
everything from reading the MP4 container to decoding the video had
to be built from scratch. We therefore wrote both mp4Parser, which
reads the MP4 structure, and linaH264, which decodes H.264, without
borrowing an existing decoder.

The supported video format is H.264 Constrained Baseline only.
Main and High profiles, CABAC, and B-frames are out of scope.
Input video is converted to Baseline beforehand with the bundled
`makeBaselineMp4.py`. Audio is converted to MP3 (32 kHz, mono),
the format Spresense AudioClass can output; AAC cannot be played
as audio.

## 2. Related Work

Sony provides MP3DEC as a loadable decoder binary placed in `BIN/`,
installed by an installer sketch. This work follows the same
placement model for video. In our searches, we did not find a prior
example of MP4 being demuxed and H.264-decoded for playback on the
Spresense itself, nor a third-party example of a self-made decoder
binary placed in `BIN/` and executed in this way. We do not claim
that no such work exists; only that none was found in the range we
searched.

## 3. Design

### 3.1 mp4Parser and linaH264

mp4Parser reads the MP4 container structure. linaH264 decodes
H.264 Constrained Baseline. Both were written from scratch for
this work; no existing decoder was embedded.

### 3.2 MP4DEC as a separate file

Once the decoder existed, we separated it from the player instead
of embedding it, so that it can be used in the same way as MP3.
MP4DEC is placed in `BIN/MP4DEC`, mirroring Sony's MP3DEC in
`BIN/MP3DEC`. The location may be microSD (`/mnt/sd0/BIN`) or
SPI-Flash (`/mnt/spif/BIN`); it is installed once by flashing
`mp4_dec_installer`.

Because the decoder is a separate file, it can be used on its own
without a display. The output is pictures already decoded on the
Spresense side, not the MP4 stream itself, so the decoded pictures
can also be fed to streaming.

### 3.3 Display as BIN/ILI9341 and the ABI

The display is also a separate file, `BIN/ILI9341`. Both CYD and
Spresense use an ILI9341 panel, so the file is named ILI9341 rather
than an abstract screen name. The player stays thin: the decoder is
loaded from `BIN/MP4DEC` and the display from `BIN/ILI9341`, and the
installer installs both.

![BIN/](img/bin.svg)

**Figure.** Contents of `BIN/`. MP4DEC and ILI9341 are this work and are installed by `mp4_dec_installer`; MP3DEC, MP3ENC, SRC (sample rate converter) and WAVDEC are Sony standard / system binaries and are not bundled.

The ABI is the agreement between the player and the contents of a
BIN file: the list of functions and the shape of their arguments.
With the same agreement on CYD and Spresense, the player stays the
same and only the BIN contents change per board. MP4DEC has an ABI
and ILI9341 has an ABI; the ILI9341 side covers init, panel size,
strip drawing, fillRect, color bars, the extracting dialog, text,
and fps display, and carries a version.

To write your own player against these ABIs, see the ABI manual,
[readme.abi.en.md](readme.abi.en.md), which documents the `BIN/MP4DEC`
and `BIN/ILI9341` function tables, argument shapes, and call order.

### 3.4 Audio extraction

Figure 1 shows the overall structure, and Figure 2 shows the MP3 extraction flow.

![Figure 1](img/structure.svg)

**Figure 1.** System structure. Video is decoded by MP4DEC into pictures for the display; audio is extracted as MP3 by the player sketch, stored in a temporary file, and played through Sony's MP3DEC.

An MP4 file contains video and audio as separate samples. Video is
decoded into pictures by MP4DEC; audio is stored as MP3. The MP3
is extracted not by MP4DEC but by the player sketch.

![Figure 2](img/audioExtract.svg)

**Figure 2.** MP3 extraction flow. At playback start and file switching, `setupAudio()` / `extractAudio()` receive audio samples from MP4DEC via `audioSample()`, concatenate them into a temporary file on SPI-Flash (falling back to microSD), and `startAudio()` feeds the AudioClass FIFO.

At playback start and at file switching, the sketch's
`setupAudio()` runs; this is the period when the display shows a
color bar and `extracting...`. `extractAudio()` calls MP4DEC's
entry point `audioSample()`, receives audio samples one by one,
concatenates the MP3 data, and writes it to a temporary file,
first `/mnt/spif/spreMp4Audio.tmp` on SPI-Flash, falling back to
`/mnt/sd0/spreMp4Audio.tmp` on microSD only if it does not fit.
After writing, the audio samples on the MP4DEC side are released.
Extraction of a 15-second video took 2,089 ms on real hardware;
the wait is only at the start.

An MP4 whose audio remains AAC stops here: AudioClass outputs only
MP3 and WAV, so playback becomes video-only. Audio is therefore
converted to MP3 32 kHz mono at conversion time. If the audio is
stored as WAV, a RIFF header is prepended before writing to the
temporary file.

After extraction, `startAudio()` reopens the temporary file and
feeds the AudioClass FIFO in 6,144-byte chunks via
`writeFrames()`. The FIFO is 61,440 bytes; playback starts after
the initial fill and the consumed portion is replenished during
playback. Decoding is done by Sony's MP3DEC in `BIN/`, searched
on SPI-Flash first and then on microSD. If video falls behind
audio, playback skips to a keyframe to catch up.

The sketch holds both paths, picture and sound, and runs them
on the same clock.

## 4. Implementation

The player draws MP4DEC's pictures on the B-Stem 4CM01 Display
(ILI9341, 320x240) and plays MP3 audio through Sony's MP3DEC.
Pictures are fitted into 320x240 preserving aspect ratio; they
are not stretched to 320x240.

Requirements and operation:

- Spresense main board with extension board, microSD card (FAT32)
- B-Stem 4CM01 Display (ILI9341), standard SPI wiring on the
  extension board (D13=SCK, D12=MISO, D11=MOSI, D10=CS, D9=DC,
  D8=RESET)
- Arduino IDE; no display library (self-made ILI9341 SPI-direct + DMA)
- ffmpeg / ffprobe for conversion
- Tools > Memory set to 1152 Kbyte; at 1536 Kbyte no tile remains
  for Audio and there is no sound

Video is prepared with `makeBaselineMp4.py`: H.264 Constrained
Baseline video, MP3 32 kHz mono audio, 15 fps, with fade-in/out
baked in aligned to the first and last frames. The output name
(160 / 240 / 320) determines the width, with aspect ratio following
the input (e.g. 160x90, 320x180 for 16:9). The MP4 is placed in the
microSD root as `sample.mp4` or `sample.*.mp4`; other names are
not picked up. Playback width is read from the MP4 contents, not
from the file name.

MP4DEC and ILI9341 are installed once by flashing
`spreMp4Player/mp4_dec_installer/mp4_dec_installer.ino` and entering `1`
(SD Card) or `2` (SPI-Flash) on the serial monitor (115200),
confirming `Done. verify=OK`. MP3DEC is Sony's and is not bundled;
it is installed once with the Arduino IDE Spresense sample
`mp3_dec_installer`. Without it, playback is video-only.

Playback is started by flashing `spreMp4Player/spreMp4Player.ino`. The sketch
lists `sample.*.mp4` in the SD root and plays `sample.mp4` by
default (or the first file if absent). During playback, serial
keys `1`-`9` switch files and `a` toggles audio. The display
shows frame rate and resolution at the lower left, e.g.
`[*] 14.0 fps (160x90 => 320x180)`.

| File | Role |
|---|---|
| `spreMp4Player/spreMp4Player.ino` | Player (setup and loop only) |
| `spreMp4Player/mp4player.hpp` | Player body |
| `spreMp4Player/makeBaselineMp4.py` | Video conversion (Baseline + MP3, fade-in/out, CYD 8 kHz mono option) |
| `spreMp4Player/mp4_dec_installer/mp4_dec_installer.ino` | Installs MP4DEC and ILI9341 to SD / SPI-Flash |
| `spreMp4Player/mp4_dec_installer/mp4DecAbi.hpp` / `mp4DecLoader.hpp` | MP4DEC entry point and loader |
| `spreMp4Player/mp4_dec_installer/ili9341Abi.hpp` / `ili9341Loader.hpp` | ILI9341 entry point and loader |
| `spreMp4Player/mp4_dec_installer/MP4DEC.c` / `MP4DEC.h` | MP4DEC binary (text form) |
| `spreMp4Player/mp4_dec_installer/ILI9341.c` / `ILI9341.h` | ILI9341 binary (text form, self-made SPI-direct + DMA) |

## 5. Evaluation

Measurements are from real hardware.

| Video size | Displayed frame rate |
|---|---|
| 160x90 | 14.0 fps |
| 240x136 | 6.4-7.1 fps |

Audio extraction for a 15-second video took 2,089 ms. The
bottleneck is decoding rather than drawing. Playable width is
about 320 at most; 640 and above cannot be played due to
insufficient memory.

A demonstration video is available (Figure 3):
<a href="https://vimeo.com/1256965043" target="_blank" rel="noopener noreferrer"><img src="img/videoThumb.svg" alt="Figure 3"></a>

**Figure 3.** Demonstration video (click to play on Vimeo): "Thank you, Spresense", 2026.

160

<a href="https://vimeo.com/1257340803" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797076-8f98f3ae5abc76880b6c751d35dd50ed49b2695537d9162d6d94f632193ba90c-d_640x360?region=us" alt="160"></a>

240

<a href="https://vimeo.com/1257340801" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797232-d188644edcafd7a2002bec74075f1e5e5c54385b44dc8c6ab25326c71c1864e8-d_640x360?region=us" alt="240"></a>

320

<a href="https://vimeo.com/1257340804" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797206-fcd7d7d0e813248b1997d44672642d59bf7134a4009de46d2c1ee4486fa28af6-d_640x360?region=us" alt="320"></a>

320(Bad Apple)

<a href="https://vimeo.com/1257340841" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797290-5fc2459520e0f200553bd3376e6a959b30ff9d9b222d3d8e1a504a539b9fb521-d_640x360?region=us" alt="320(Bad Apple)"></a>

320(映画トレーラー風）

<a href="https://vimeo.com/1257340802" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797321-bd83806fff0ebd5ea530f6d74dc210fb4a113eb4e9b1e59eaff9e6bf9f943963-d_640x360?region=us" alt="320(映画トレーラー風）"></a>

## 6. Limitations

- H.264 Constrained Baseline only; Main/High profiles, CABAC,
  and B-frames are not supported.
- Audio must be MP3 (32 kHz mono) or WAV; AAC audio results in
  video-only playback.
- Playable width is about 320 at most; 640 and above exceed
  available memory.
- Frame rate decreases with size: 14.0 fps at 160x90,
  6.4-7.1 fps at 240x136, limited by decoding.
- MP3DEC is Sony's decoder and is not bundled.
- The MP4DEC source code is not published; it will remain
  unpublished until Sony asks for it.

## 7. Conclusion

We built MP4 playback on Spresense from scratch: an MP4 parser
and an H.264 Constrained Baseline decoder, packaged as MP4DEC,
a standalone decoder file placed in `BIN/MP4DEC` in the same way
as Sony's MP3DEC. Combined with MP3 extraction in the player
sketch and playback through MP3DEC, this achieves synchronized
video and audio on real hardware, at 14.0 fps for 160x90 and
6.4-7.1 fps for 240x136. Because the decoder is a separate file
that outputs decoded pictures, it can be used without a display
and can feed streaming. Thank you for four years, Spresense.
