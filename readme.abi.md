# readme.abi

[English](readme.abi.en.md)

`BIN/MP4DEC` と `BIN/ILI9341` のABIマニュアルです

ABIはプレイヤーとBINの中身が交わす約束です

関数の⼀覧と引数の形です

一番簡単な再生は [readme.simple.md](readme.simple.md) です

ここは自分でプレイヤーを書く人向けです

## 全体

```
mp4ファイル
   |
   | readAt / fileSize        (ホスト側が用意)
   v
BIN/MP4DEC ---- RGB565の絵 ----> BIN/ILI9341 ---- SPI/DMA ----> 液晶
   |                                  ^
   | audioSample                      | millis / GPIO / SPI / DMA
   v                                  (ホスト側が用意)
MP3などの音声サンプル
```

- デコーダーは `BIN/MP4DEC`
  入口は `mp4DecAbi.hpp` と `mp4DecLoader.hpp`
- 画面は `BIN/ILI9341`
  入口は `ili9341Abi.hpp` と `ili9341Loader.hpp`
- どちらも `spreMp4Player/mp4_dec_installer/` にあります
  `examples/simplePlayer/mp4_dec_installer/` にも同じものがあります
- BINは初回だけ `mp4_dec_installer.ino` で
  microSD (`/mnt/sd0/BIN`) かSPI-Flash (`/mnt/spif/BIN`) へ入れます
- 読み込みはSPI-Flashを先に探して
  無ければmicroSDを探します
- 約束が合わなければ読み込みません
  `version` で見分けます
  MP4DECは現在3、ILI9341は現在1です

## 読み込む

ホスト側の関数表 `Mp4DecHost` / `Ili9341Host` を用意して
loaderへ渡します

```cpp
#include "mp4_dec_installer/mp4DecLoader.hpp"
#include "mp4_dec_installer/ili9341Loader.hpp"

static Mp4DecLoaded mp4dec;
static Ili9341Loaded ili9341Loaded;

if (!ili9341LoadAny(&ili9341Host, &ili9341Loaded)) {
  Serial.println(ili9341Loaded.error);   // 理由が入る
  return;
}
const Ili9341Api* lcd = ili9341Loaded.api;

if (!mp4DecLoadAny(&mp4Host, &mp4dec)) {
  Serial.println(mp4dec.error);           // 理由が入る
  return;
}
const Mp4DecApi* api = mp4dec.api;
```

- `mp4DecLoadAny(host, out)` / `ili9341LoadAny(host, out)`
  成功で `true`、`out->api` に関数表が入ります
  `out->path` に読み込んだ場所、`out->version` に版が入ります
  失敗で `false`、`out->error` に理由が入ります
- ホスト側の関数表は読み込み後も使われ続けます
  静的に置いて、消さないでください
- 読み込んだBINは解放しません
  プログラムが終わるまでそのまま使います
- ホスト側の関数表の実物は
  `spreMp4Player/mp4player.hpp` の `mp4Host` と `ili9341Host` です
  自分で書く時はこれを写してください

# BIN/MP4DEC

## ホスト側が用意するもの `Mp4DecHost`

| 関数 | 役目 |
|---|---|
| `mallocFn` / `freeFn` | メモリ確保と解放。標準の `malloc` / `free` でよい |
| `memcpyFn` / `memsetFn` / `memmoveFn` / `memcmpFn` / `strlenFn` | 標準の同名関数でよい |
| `vsnprintfFn` | 標準の `vsnprintf` でよい |
| `readAt(ctx, pos, buf, len)` | mp4ファイルの `pos` から `len` バイト読む。全部読めたら `true` |
| `fileSize(ctx)` | mp4ファイルの大きさ (バイト) |
| `refSetSlotBytes(ctx, n)` | 参照フレーム1枚分の置き場の大きさが決まった時に呼ばれる |
| `refWritePic(ctx, slot, data, n)` | 参照フレームを `slot` 番の置き場へ書く |
| `refReadWindow(ctx, slot, offset, dst, n)` | `slot` 番の置き場の `offset` から `n` バイト読む |

- `ctx` は `create(ctx)` で渡したものがそのまま戻ってきます
  ファイルを持ち回るのに使えます。使わなければ `nullptr` でよいです
- 参照フレームの置き場は、大きい動画でメモリが足りない時に使います
  置き場はファイル1個で足ります
  `slot * slotBytes` の位置へ書いて、同じ位置から読む形です
  実物は `mp4player.hpp` の `SdRefStore` です
- 使うかどうかは `info` の `spillNeeded` で分かります
  `1` の時は、デコードを始める前に置き場ファイルを開いてください

## 関数表 `Mp4DecApi`

### `version`

ABIの版です。現在は3です

`preallocate` は版3からです
呼ぶ前に `api->version >= 3 && api->preallocate` と確認してください

### `create(ctx)` / `destroy(dec)`

```cpp
void* dec = api->create(ctx);   // 失敗で nullptr
api->destroy(dec);              // nullptr でもよい
```

デコーダーを1個作ります
ファイルを開く前に作り、使い終わったら壊します
次のファイルへ移る時は、古いものを壊してから新しく作ります

### `open(dec)`

```cpp
bool ok = api->open(dec);
```

`readAt` / `fileSize` でmp4を読んで、映像と音声の表を作ります
失敗したら `info` の `error` に理由が入ります

対応はH.264 Constrained Baseline (profile 66) だけです
MainもHighもCABACもBフレームも対象外です
動画は同梱 `makeBaselineMp4.py` で変換してください

### `info(dec, out)`

```cpp
Mp4DecInfo dinfo;
api->info(dec, &dinfo);
```

今の状態を `Mp4DecInfo` へ写します
`open` の後と、`decodeNext` のたびに呼び直してください

| 項目 | 意味 |
|---|---|
| `width` / `height` | 映像の大きさ。ファイル名ではなくmp4の中身から読む |
| `profile` | H.264 profile。66がBaseline |
| `codec` | 映像コーデック名。例 `avc1` |
| `sampleCount` | 映像サンプル数 (使える分) |
| `totalSampleCount` | 映像サンプル数 (ファイルにある全部) |
| `fps100` | fpsの100倍。15fpsなら1500 |
| `frameIndex` | 次に読む映像サンプルの番号 |
| `decodedCount` | デコードできた枚数 |
| `estimatedHeapBytes` | デコードに要るメモリの目安 (バイト) |
| `boxCount` | mp4のboxの数。`box()` で中身が見える |
| `spillNeeded` | 参照フレームの置き場が要るなら1 |
| `audioPresent` | 音声があるなら1 |
| `audioCodec` | 1=AAC、2=MP3、3=PCM (sowt/twos)、0=なし/不明 |
| `audioRate` / `audioChannels` | 音声のサンプルレートとチャンネル数 |
| `audioSampleCount` | 音声サンプル数 (使える分) |
| `audioTotalSampleCount` | 音声サンプル数 (ファイルにある全部) |
| `truncated` | サンプル表が上限で切れていたら1 |
| `error` | 最後の失敗の理由。成功時は空のこともある |

サンプル表の上限は1トラック49152サンプルです
超えた分は切れて、`truncated` が1になります

### `box(dec, i, typeOut, pos, size)`

```cpp
char type[8];
uint64_t pos, size;
api->box(dec, i, type, &pos, &size);   // i は 0 .. boxCount-1
```

mp4のboxを1個ずつ見ます
`type` に `ftyp` や `moov` などの名前が入ります
調べもの用です。再生には要りません

### `decodeNext(dec, outW, outH)`

```cpp
int w, h;
bool ok = api->decodeNext(dec, &w, &h);
```

次の1枚をデコードします
成功で `true`、絵はデコーダーの中にあります
`w` / `h` には映像の半分の大きさが入ります

最後まで行くと最初へ戻って繰り返します
失敗したら `info` の `error` に理由が入ります

### `convertScaledRows(dec, y0, rows, outW, div, out)`
### `convertScaledRowsBE(dec, y0, rows, outW, div, out)`

```cpp
api->convertScaledRows(dec, y0, rows, outW, div, out);
```

デコードした絵をRGB565へ変換して `out` へ書きます
`decodeNext` の成功後、次の `decodeNext` の前に呼んでください

- `y0` / `rows` は出力側の行です
  全部を一度に変換せず、数行ずつ分けて呼べます
  `out` には `rows * outW` 個の `uint16_t` が要ります
- `outW` は出力の幅です
- `div` は縮小の割り算です
  `1` でそのまま、`2` で縦横半分です
  幅320を超える映像は `2` にします
- `convertScaledRows` は普通のRGB565です
  DMAで送る時はこちらです
- `convertScaledRowsBE` はバイトを入れ替えたRGB565です
  `pushStripRowsBE` で送る時はこちらです

### `audioSample(dec, i, buf, cap)` / `freeAudioSamples(dec)`

```cpp
uint32_t n = api->audioSample(dec, i, buf, sizeof(buf));
```

音声サンプルを1個、`buf` へ写します
戻りは書いたバイト数、失敗で0です
`i` は `0 .. audioSampleCount-1` です

- AAC (`audioCodec` 1) はADTSヘッダを付けた形で出ます
- MP3 (`audioCodec` 2) はそのまま出ます
  全部つなげばMP3ファイルになります
- PCM (`audioCodec` 3) は生のPCMです
  WAVにする時は先頭にRIFFヘッダを付けてください

取り出し終わったら `freeAudioSamples(dec)` で
音声の表を解放できます。映像の再生は続けられます

### `seekKeyframeAtOrBefore(dec, target)`

```cpp
bool ok = api->seekKeyframeAtOrBefore(dec, target);
```

`target` 以前で一番近いキーフレームへ進めます
音に映像が追いつかない時に、飛んで追いつくためのものです

進む方向だけです
今の位置より前へは戻れません。その時は `false` です
成功したら次の `decodeNext` がそのキーフレームから出ます

### `preallocate(dec)`

```cpp
if (api->version >= 3 && api->preallocate) api->preallocate(dec);
```

次のデコードで使うメモリを先に確保します
呼ばなくても再生できます
呼ぶなら最初の1枚を出して、音声の用意が終わってからです

## 呼び順

```cpp
void* dec = api->create(nullptr);
if (!dec) { /* メモリ不足 */ }
if (!api->open(dec)) {
  Mp4DecInfo dinfo;
  api->info(dec, &dinfo);
  Serial.println(dinfo.error);
}
Mp4DecInfo dinfo;
api->info(dec, &dinfo);
// dinfo.spillNeeded が1なら参照フレームの置き場を開く
// 音声は audioSample() で全部取り出してから freeAudioSamples()

int div = dinfo.width > 320 ? 2 : 1;
int outW = (int)dinfo.width / div;
int outH = (int)dinfo.height / div;

for (;;) {
  int w, h;
  if (!api->decodeNext(dec, &w, &h)) break;
  // convertScaledRows / convertScaledRowsBE で絵を取り出す
}
api->destroy(dec);
```

# BIN/ILI9341

画面は320x240です

## ホスト側が用意するもの `Ili9341Host`

| 関数 | 役目 |
|---|---|
| `mallocFn` / `freeFn` ほか標準関数 | MP4DEC側と同じ。標準の同名関数でよい |
| `millisFn` / `delayFn` | 時刻 (ms) と待ち |
| `gpioModeFn(pin, mode)` / `gpioWriteFn(pin, value)` | GPIOの設定と出力。mode 1は出力 |
| `spiSetupFn()` | SPIの用意。成功で `true` |
| `spiLockFn()` / `spiUnlockFn()` | SPI転送の開始と終了 |
| `spiWriteBytesFn(buf, len)` | バイト列を送る |
| `spiWriteWordsBEFn(buf, count)` | バイト入れ替え済みRGB565を送る |
| `dmaAvailableFn()` | DMAが使えるなら `true` |
| `dmaPushFn(buf, count)` | 普通のRGB565をDMAで送り始める |
| `dmaWaitFn()` | DMAの終わりを待つ。成功で `true` |

ピンはDCがD9、CSがD10、RESETがD8です
配線は拡張ボード標準SPI配置です
(D13=SCK、D12=MISO、D11=MOSI、D10=CS、D9=DC、D8=RESET)

ホスト側の実物は `mp4player.hpp` の `ili9341Host` です
SPIとDMAの細部は基板ごとに違うので、これを写してください

## 関数表 `Ili9341Api`

### `version` / `width` / `height`

ABIの版と画面の大きさです
現在は版1、320x240です

### `begin()`

```cpp
if (!lcd->begin()) { /* SPIの用意に失敗 */ }
```

液晶を初期化して、画面を黒にします
最初に1回呼んでください

### `present()`

何もしません
絵は描いた時点で画面へ出ています
形を揃えるための入口です

### `fillRect(x, y, w, h, color565)`

```cpp
lcd->fillRect(0, 0, 320, 240, 0x0000);   // 黒
```

矩形をRGB565の色で塗ります
色は普通のRGB565です。赤 `0xF800`、緑 `0x07E0`、青 `0x001F`、白 `0xFFFF`
画面の外へはみ出さないように呼んでください

### `beginFrame(x, y, w, h)` / `endFrame()`

絵を出す窓を開けて、閉じます
窓の中へ上から順にストリップを送ります

### `pushStripRowsBE(w, rows, pixelsBE)`

```cpp
lcd->beginFrame(x, y, w, h);
lcd->pushStripRowsBE(w, rows, pixelsBE);   // 上から順に
lcd->endFrame();
```

`rows` 行分の絵を送ります
`pixelsBE` はバイト入れ替え済みRGB565です
`convertScaledRowsBE` の出力がそのまま使えます
送った行数は数えられていて、窓の高さを超えた分は捨てられます

### `dmaAvailable()` / `pushStripDmaAsync(w, rows, pixels)` / `waitDma()`

```cpp
lcd->beginFrame(x, y, w, h);
if (lcd->dmaAvailable() && lcd->pushStripDmaAsync(w, rows, pixels)) {
  // 送っている間に次のストリップを変換できる
  lcd->waitDma();   // バッファを使い回す前に待つ
} else {
  // pixels を入れ替えて pushStripRowsBE へ
}
lcd->endFrame();
```

DMAで送ります。`pixels` は普通のRGB565です
`convertScaledRows` の出力がそのまま使えます

- 1回に送れるのは `w * rows` が4095個までです
  超えると `false` が戻ります。行を分けてください
- 送り終わるまで `pixels` を書き換えないでください
  バッファを2枚持って交互に使うと速くなります
- `waitDma()` が `false` の時はDMAが使えなくなっています
  `pushStripRowsBE` へ切り替えてください

### `drawColorBars()`

カラーバーを出します
起動時と、音声を取り出している間に出す絵です

### `drawProgressDialog(title, percent)`

```cpp
lcd->drawProgressDialog("sample.320.mp4", 50);
```

題名と進み具合のバーを出します
`percent` は0から100です。超えた分は丸められます
同じ題名で数字だけ増やして呼ぶと、バーだけ伸びます

### `drawText(text, x, y)`

小さい文字を黒地に白で出します
高さ10ピクセル、1文字8ピクセル幅です
使える文字は小文字と数字と記号の一部です
画面からはみ出すと何も出ません

### `drawFps(fps10, srcW, srcH, outW, outH)`

```cpp
lcd->drawFps(140, 160, 90, 320, 180);
// 画面左下に [*] 14.0 fps (160x90 => 320x180)
```

fps表示です。`fps10` はfpsの10倍です
呼ぶたびに `[*]` の中が回ります

## 組み合わせ

デコードした絵をそのまま画面へ出す最小の形です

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

動く実物は `examples/simplePlayer/simplePlayer.ino` と
`spreMp4Player/mp4player.hpp` です
音声の取り出し、画角の計算、DMAの使い回しはそちらを見てください
