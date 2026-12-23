# readme.abi

[日本語](readme.abi.md)

The ABI manual for `BIN/MP4DEC` and `BIN/ILI9341`.

The ABI is the agreement between the player and the BIN contents:
the list of functions and the shape of their arguments.

For the simplest playback, see [readme.simple.md](readme.simple.md).

This manual is for writing your own player.

## Overview

```
mp4 file
   |
   | readAt / fileSize        (provided by the host)
   v
BIN/MP4DEC ---- RGB565 picture ----> BIN/ILI9341 ---- SPI/DMA ----> LCD
   |                                      ^
   | audioSample                          | millis / GPIO / SPI / DMA
   v                                      (provided by the host)
MP3 and other audio samples
```

- The decoder is `BIN/MP4DEC`.
  Its entry points are `mp4DecAbi.hpp` and `mp4DecLoader.hpp`.
- The display is `BIN/ILI9341`.
  Its entry points are `ili9341Abi.hpp` and `ili9341Loader.hpp`.
- Both live in `spreMp4Player/mp4_dec_installer/`.
  The same files are also in `examples/simplePlayer/mp4_dec_installer/`.
- Install the BINs once with `mp4_dec_installer.ino`,
  into microSD (`/mnt/sd0/BIN`) or SPI-Flash (`/mnt/spif/BIN`).
- Loading searches SPI-Flash first, then microSD.
- A BIN whose agreement does not match is not loaded.
  Check `version`: MP4DEC is currently 3, ILI9341 is currently 1.

## Loading

Prepare the host function tables, `Mp4DecHost` / `Ili9341Host`,
and pass them to the loaders.

```cpp
#include "mp4_dec_installer/mp4DecLoader.hpp"
#include "mp4_dec_installer/ili9341Loader.hpp"

static Mp4DecLoaded mp4dec;
static Ili9341Loaded ili9341Loaded;

if (!ili9341LoadAny(&ili9341Host, &ili9341Loaded)) {
  Serial.println(ili9341Loaded.error);   // the reason is here
  return;
}
const Ili9341Api* lcd = ili9341Loaded.api;

if (!mp4DecLoadAny(&mp4Host, &mp4dec)) {
  Serial.println(mp4dec.error);           // the reason is here
  return;
}
const Mp4DecApi* api = mp4dec.api;
```

- `mp4DecLoadAny(host, out)` / `ili9341LoadAny(host, out)`
  return `true` on success, with the function table in `out->api`,
  the loaded location in `out->path`, and the version in `out->version`.
  On failure they return `false`, with the reason in `out->error`.
- The host function tables keep being used after loading.
  Keep them static; do not delete them.
- A loaded BIN is never freed.
  Use it as is until the program ends.
- The working host tables are `mp4Host` and `ili9341Host`
  in `spreMp4Player/mp4player.hpp`.
  Copy those when writing your own.

# BIN/MP4DEC

## What the host provides: `Mp4DecHost`

| Function | Role |
|---|---|
| `mallocFn` / `freeFn` | Allocate and free memory. Plain `malloc` / `free` will do |
| `memcpyFn` / `memsetFn` / `memmoveFn` / `memcmpFn` / `strlenFn` | The standard functions of the same name will do |
| `vsnprintfFn` | Plain `vsnprintf` will do |
| `readAt(ctx, pos, buf, len)` | Read `len` bytes of the mp4 file from `pos`. Return `true` when all bytes were read |
| `fileSize(ctx)` | Size of the mp4 file, in bytes |
| `refSetSlotBytes(ctx, n)` | Called when the size of one reference-frame slot is decided |
| `refWritePic(ctx, slot, data, n)` | Write a reference frame into slot number `slot` |
| `refReadWindow(ctx, slot, offset, dst, n)` | Read `n` bytes from `offset` in slot number `slot` |

- `ctx` is whatever was passed to `create(ctx)`, handed back as is.
  Use it to carry the file around, or pass `nullptr` if unused.
- The reference-frame store is used when a large video
  does not fit in memory. One store file is enough:
  write at `slot * slotBytes` and read back from the same place.
  The working example is `SdRefStore` in `mp4player.hpp`.
- `spillNeeded` in `info` tells whether the store is needed.
  When it is `1`, open the store file before decoding starts.

## Function table: `Mp4DecApi`

### `version`

The ABI version. Currently 3.

`preallocate` arrived in version 3.
Check `api->version >= 3 && api->preallocate` before calling it.

### `create(ctx)` / `destroy(dec)`

```cpp
void* dec = api->create(ctx);   // nullptr on failure
api->destroy(dec);              // nullptr is fine
```

Create one decoder.
Create it before opening a file, and destroy it when done.
When moving to the next file, destroy the old one first,
then create a new one.

### `open(dec)`

```cpp
bool ok = api->open(dec);
```

Read the mp4 through `readAt` / `fileSize`
and build the video and audio tables.
On failure, the reason is in `error` from `info`.

Only H.264 Constrained Baseline (profile 66) is supported.
Main, High, CABAC, and B-frames are out of scope.
Convert videos with the bundled `makeBaselineMp4.py`.

### `info(dec, out)`

```cpp
Mp4DecInfo dinfo;
api->info(dec, &dinfo);
```

Copy the current state into `Mp4DecInfo`.
Call it after `open`, and again after each `decodeNext`.

| Field | Meaning |
|---|---|
| `width` / `height` | Video size, read from the mp4 contents, not the file name |
| `profile` | H.264 profile. 66 is Baseline |
| `codec` | Video codec name, e.g. `avc1` |
| `sampleCount` | Number of video samples (usable part) |
| `totalSampleCount` | Number of video samples (all in the file) |
| `fps100` | fps times 100. 15 fps is 1500 |
| `frameIndex` | Index of the next video sample to read |
| `decodedCount` | Number of frames decoded so far |
| `estimatedHeapBytes` | Rough memory needed for decoding, in bytes |
| `boxCount` | Number of mp4 boxes. Inspect them with `box()` |
| `spillNeeded` | 1 when the reference-frame store is needed |
| `audioPresent` | 1 when audio is present |
| `audioCodec` | 1=AAC, 2=MP3, 3=PCM (sowt/twos), 0=none/unknown |
| `audioRate` / `audioChannels` | Audio sample rate and channel count |
| `audioSampleCount` | Number of audio samples (usable part) |
| `audioTotalSampleCount` | Number of audio samples (all in the file) |
| `truncated` | 1 when a sample table was cut at the limit |
| `error` | Reason for the last failure. May be empty on success |

The sample table limit is 49152 samples per track.
Anything beyond that is cut, and `truncated` becomes 1.

### `box(dec, i, typeOut, pos, size)`

```cpp
char type[8];
uint64_t pos, size;
api->box(dec, i, type, &pos, &size);   // i is 0 .. boxCount-1
```

Inspect the mp4 boxes one by one.
`type` receives a name such as `ftyp` or `moov`.
This is for investigation; playback does not need it.

### `decodeNext(dec, outW, outH)`

```cpp
int w, h;
bool ok = api->decodeNext(dec, &w, &h);
```

Decode the next frame.
On success it returns `true`, and the picture stays inside the decoder.
`w` / `h` receive half the video size.

At the end it wraps back to the start and repeats.
On failure, the reason is in `error` from `info`.

### `convertScaledRows(dec, y0, rows, outW, div, out)`
### `convertScaledRowsBE(dec, y0, rows, outW, div, out)`

```cpp
api->convertScaledRows(dec, y0, rows, outW, div, out);
```

Convert the decoded picture to RGB565 and write it to `out`.
Call after a successful `decodeNext`, before the next `decodeNext`.

- `y0` / `rows` are rows on the output side.
  Instead of converting everything at once,
  call it a few rows at a time.
  `out` needs room for `rows * outW` values of `uint16_t`.
- `outW` is the output width.
- `div` is the downscale divisor:
  `1` for as-is, `2` for half in both directions.
  Use `2` for video wider than 320.
- `convertScaledRows` produces plain RGB565.
  Use this one when sending by DMA.
- `convertScaledRowsBE` produces byte-swapped RGB565.
  Use this one when sending with `pushStripRowsBE`.

### `audioSample(dec, i, buf, cap)` / `freeAudioSamples(dec)`

```cpp
uint32_t n = api->audioSample(dec, i, buf, sizeof(buf));
```

Copy one audio sample into `buf`.
The return value is the number of bytes written, or 0 on failure.
`i` is `0 .. audioSampleCount-1`.

- AAC (`audioCodec` 1) comes out with an ADTS header attached.
- MP3 (`audioCodec` 2) comes out as is.
  Joining all samples gives an MP3 file.
- PCM (`audioCodec` 3) is raw PCM.
  Add a RIFF header at the front to make a WAV file.

After extracting, `freeAudioSamples(dec)` frees the audio table.
Video playback can continue.

### `seekKeyframeAtOrBefore(dec, target)`

```cpp
bool ok = api->seekKeyframeAtOrBefore(dec, target);
```

Advance to the nearest keyframe at or before `target`.
This is for skipping ahead to catch up with the audio
when the video falls behind.

Forward only.
It cannot go back before the current position; then it returns `false`.
On success, the next `decodeNext` comes out from that keyframe.

### `preallocate(dec)`

```cpp
if (api->version >= 3 && api->preallocate) api->preallocate(dec);
```

Allocate the memory the next decode will use, ahead of time.
Playback works without calling it.
If you call it, do so after showing the first frame
and finishing the audio setup.

## Call order

```cpp
void* dec = api->create(nullptr);
if (!dec) { /* out of memory */ }
if (!api->open(dec)) {
  Mp4DecInfo dinfo;
  api->info(dec, &dinfo);
  Serial.println(dinfo.error);
}
Mp4DecInfo dinfo;
api->info(dec, &dinfo);
// if dinfo.spillNeeded is 1, open the reference-frame store
// extract all audio with audioSample(), then freeAudioSamples()

int div = dinfo.width > 320 ? 2 : 1;
int outW = (int)dinfo.width / div;
int outH = (int)dinfo.height / div;

for (;;) {
  int w, h;
  if (!api->decodeNext(dec, &w, &h)) break;
  // take the picture out with convertScaledRows / convertScaledRowsBE
}
api->destroy(dec);
```

# BIN/ILI9341

The display is 320x240.

## What the host provides: `Ili9341Host`

| Function | Role |
|---|---|
| `mallocFn` / `freeFn` and the other standard functions | Same as the MP4DEC side. The standard functions will do |
| `millisFn` / `delayFn` | Time in ms, and waiting |
| `gpioModeFn(pin, mode)` / `gpioWriteFn(pin, value)` | GPIO setup and output. Mode 1 is output |
| `spiSetupFn()` | Prepare SPI. Return `true` on success |
| `spiLockFn()` / `spiUnlockFn()` | Start and end an SPI transfer |
| `spiWriteBytesFn(buf, len)` | Send a byte sequence |
| `spiWriteWordsBEFn(buf, count)` | Send byte-swapped RGB565 |
| `dmaAvailableFn()` | Return `true` when DMA is available |
| `dmaPushFn(buf, count)` | Start sending plain RGB565 by DMA |
| `dmaWaitFn()` | Wait for DMA to finish. Return `true` on success |

The pins are DC on D9, CS on D10, and RESET on D8.
The wiring is the expansion board's standard SPI layout
(D13=SCK, D12=MISO, D11=MOSI, D10=CS, D9=DC, D8=RESET).

The working host is `ili9341Host` in `mp4player.hpp`.
SPI and DMA details differ per board, so copy that one.

## Function table: `Ili9341Api`

### `version` / `width` / `height`

The ABI version and the display size.
Currently version 1, 320x240.

### `begin()`

```cpp
if (!lcd->begin()) { /* SPI setup failed */ }
```

Initialize the LCD and clear the screen to black.
Call once at the start.

### `present()`

Does nothing.
The picture is on screen the moment it is drawn.
This entry point exists to keep the shape uniform.

### `fillRect(x, y, w, h, color565)`

```cpp
lcd->fillRect(0, 0, 320, 240, 0x0000);   // black
```

Fill a rectangle with an RGB565 color.
The color is plain RGB565: red `0xF800`, green `0x07E0`,
blue `0x001F`, white `0xFFFF`.
Call it so the rectangle stays inside the screen.

### `beginFrame(x, y, w, h)` / `endFrame()`

Open a window for the picture, then close it.
Send strips into the window from top to bottom.

### `pushStripRowsBE(w, rows, pixelsBE)`

```cpp
lcd->beginFrame(x, y, w, h);
lcd->pushStripRowsBE(w, rows, pixelsBE);   // from top to bottom
lcd->endFrame();
```

Send `rows` rows of picture.
`pixelsBE` is byte-swapped RGB565;
the output of `convertScaledRowsBE` can be used as is.
Sent rows are counted, and anything beyond the window height
is discarded.

### `dmaAvailable()` / `pushStripDmaAsync(w, rows, pixels)` / `waitDma()`

```cpp
lcd->beginFrame(x, y, w, h);
if (lcd->dmaAvailable() && lcd->pushStripDmaAsync(w, rows, pixels)) {
  // convert the next strip while this one is being sent
  lcd->waitDma();   // wait before reusing the buffer
} else {
  // byte-swap pixels and use pushStripRowsBE
}
lcd->endFrame();
```

Send by DMA. `pixels` is plain RGB565;
the output of `convertScaledRows` can be used as is.

- One send holds at most 4095 values of `w * rows`.
  Beyond that it returns `false`; split the rows.
- Do not rewrite `pixels` until sending finishes.
  Two buffers used in turn make it faster.
- When `waitDma()` returns `false`, DMA is no longer available.
  Switch to `pushStripRowsBE`.

### `drawColorBars()`

Show color bars.
This is the picture shown at startup
and while audio is being extracted.

### `drawProgressDialog(title, percent)`

```cpp
lcd->drawProgressDialog("sample.320.mp4", 50);
```

Show a title and a progress bar.
`percent` is 0 to 100; anything beyond is clamped.
Calling again with the same title and a larger number
only extends the bar.

### `drawText(text, x, y)`

Show small text, white on black.
Height 10 pixels, 8 pixels per character.
Usable characters are lowercase letters, digits, and some symbols.
If it would run off the screen, nothing is shown.

### `drawFps(fps10, srcW, srcH, outW, outH)`

```cpp
lcd->drawFps(140, 160, 90, 320, 180);
// bottom-left of the screen: [*] 14.0 fps (160x90 => 320x180)
```

The fps display. `fps10` is fps times 10.
The inside of `[*]` rotates on each call.

## Putting it together

The smallest shape that puts a decoded picture straight on screen.

```cpp
lcd->begin();
lcd->drawColorBars();
lcd->present();

void* dec = api->create(nullptr);
api->open(dec);
Mp4DecInfo dinfo;
api->info(dec, &dinfo);

int div = dinfo.width > 320 ? 2 : 1;
int outW = (int)dinfo.width / div;
int outH = (int)dinfo.height / div;
static uint16_t strip[320 * 12];

for (;;) {
  int w, h;
  if (!api->decodeNext(dec, &w, &h)) break;
  lcd->beginFrame(0, 0, outW, outH);
  for (int y = 0; y < outH; y += 12) {
    int rows = outH - y < 12 ? outH - y : 12;
    api->convertScaledRowsBE(dec, y, rows, outW, div, strip);
    lcd->pushStripRowsBE(outW, rows, strip);
  }
  lcd->endFrame();
}
```

Working examples are `examples/simplePlayer/simplePlayer.ino`
and `spreMp4Player/mp4player.hpp`.
See those for audio extraction, aspect-ratio math,
and reusing DMA buffers.
