# spreMp4Player

## 副題：最後のご奉公

Spresenseでmp4を再生する。映像は自作デコーダー `MP4DEC` で
Spresense側でデコードし、B-Stem4CM01Display (ILI9341、320x240) へ出す。
音声はMP3をSonyの `MP3DEC` で再生する。

## 経緯

### 最初から組む

Spresenseでmp4を再生するには、mp4の読み取りから映像の
デコードまでを自前で組む必要があった。そこで、mp4ファイルの
構造を読むmp4Parserと、H.264をデコードするlinaH264を、
既存のデコーダーを借りずに最初から組んだ。

対応するのはH.264 Constrained Baselineのみである。
Main / HighプロファイルやCABAC、Bフレームは対象外で、
動画は同梱の `makeBaselineMp4.py` でBaselineへ変換してから
再生する。音声も、SpresenseのAudioClassで出せるMP3
(32kHz mono) へ変換する。AACのままでは音が出ない。

### MP4DECあればいんぢゃね？

デコーダーが出来たところで、それをプレイヤーの中へ
埋め込むのではなく、別ファイルのデコーダーとして切り分けた。
SonyのMP3DECが `BIN/MP3DEC` に置かれて読み込まれるのと
同じ置き方で、`BIN/MP4DEC` に置く。これが目玉である。

置き場所はmicroSD (`/mnt/sd0/BIN`) でもSPI-Flash
(`/mnt/spif/BIN`) でもよい。初回だけ
`mp4_dec_installer` を焼いて入れる。

別ファイルにしたので、液晶が無くてもデコーダー単体で
使える。mp4そのものを流すのではなく、Spresense側で
デコード済みの絵を出す形なので、ストリーミングへも
流せる。

### 結合

最後に、MP4DECの出す絵をB-Stem4CM01Display
(ILI9341、320x240) へ描き、音声はMP3をSonyの
`MP3DEC` で再生する形に結合した。絵は画角を保って
320x240へ収める。320x240へ引き伸ばさない。

実機では、160x90で14.0fps表示、240x136で
6.4〜7.1fpsまで出た。律速は描画よりデコード側である。
再生できるのは幅320までを目安にすること。640以上は
メモリ不足で再生できない。

## 動画

（動画URLをここに貼る）

## 使い方

**Tools > Memory > 1152 Kbyte にすること。**
1536 KbyteではAudio用タイルが残らず、音が出ない。

### 用意するもの

- Spresense本体＋拡張ボード、microSDカード (FAT32)
- B-Stem4CM01Display (ILI9341)。配線は拡張ボードの標準SPI配置
  (D13=SCK、D12=MISO、D11=MOSI、D10=CS、D9=DC、D8=RESET)
- Arduino IDE。ライブラリはLovyanGFXを入れておく
- 変換にffmpeg / ffprobe (PATHに入れておく)

### 動画を作る

同梱の `makeBaselineMp4.py` で変換する。映像はH.264 Constrained
Baseline、音声はMP3 32kHz mono、15fpsになる。AACのままでは音が出ない。
FI/FOもこのpyが最初・最後のフレームに合わせて焼き込む。

```
py makeBaselineMp4.py in.mp4 sample.160.mp4
py makeBaselineMp4.py in.mp4 sample.320.mp4
py makeBaselineMp4.py in.mp4 sample.mp4
```

- 出力名の160 / 240 / 320で幅が決まる。画角は入力に合わせる
  (16:9なら160x90、320x180)。
- 再生できるのは幅320までを目安にすること。640以上はメモリ不足で
  再生できない (画面に無理と表示して、再生できるファイルへ戻る)。

出来たmp4をmicroSDのルートへ置く。ファイル名は `sample.mp4` か
`sample.*.mp4` (例: `sample.160.mp4`) にすること。それ以外は拾わない。
再生時の幅はファイル名ではなく、mp4の中身から読む。

### MP4DECとMP3DECを入れる

どちらも `BIN/` に入れる。置き場所はmicroSD (`/mnt/sd0/BIN`) でも
SPI-Flash (`/mnt/spif/BIN`) でもよい。

- `MP4DEC`: 初回だけ `mp4_dec_installer/mp4_dec_installer.ino` を
  焼き、シリアルモニタ (115200) で `1` (SD Card) か `2` (SPI-Flash) を
  入力し、`Done. verify=OK` を確認する。
- `MP3DEC` (Sony製、同梱していない): Arduino IDEのSpresenseサンプル
  `mp3_dec_installer` を1回焼いて、SPI-FlashかmicroSDへ入れておく。
  無いと映像だけになる。

### 再生する

1. `spreMp4Player.ino` を焼く。
2. シリアルモニタ (115200) で起動表示と
   `MP4DEC loaded .../BIN/MP4DEC ...` を確認する。
3. SDルートの `sample.*.mp4` を一覧表示し、既定で `sample.mp4`
   (無ければ先頭) を再生する。
4. 再生中、シリアルで切り替える。
   - `1`〜`9`: 一覧の番号のファイルへ切り替える
   - `a`: 音のON/OFF
5. 液晶左下に `[*] 14.0 fps (160x90 => 320x180)` の形で
   fpsと解像度が出る。絵は比率を保って320x240へ収める。

音声の抽出中はカラーバーと `extracting...` が出る。

### ファイル

| ファイル | 役割 |
|---|---|
| `spreMp4Player.ino` | 本体 |
| `ili9341Lcd.hpp` | 液晶 (LovyanGFX、ILI9341) |
| `mp4DecAbi.hpp` / `mp4DecLoader.hpp` | MP4DECの入口と読み込み |
| `mp4_dec_installer/` | MP4DECをSD / SPI-Flashへ入れる |
| `makeBaselineMp4.py` | 動画の変換 (Baseline + MP3、FI/FO焼き込み) |

## さいごに

（ここに書く）
