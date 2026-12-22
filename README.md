# spreMp4Player

## 副題：最後のご奉公

Spresenseでmp4を再生するの、映像は私が組んだデコーダー
`MP4DEC` でSpresense側でデコードしてB-Stem4CM01Display
(ILI9341、320x240) へ出すの、音声はMP3をSonyの
`MP3DEC` で再生するの。

## 経緯

### 最初から組む

Spresenseでmp4を再生するにはmp4の読み取りから映像の
デコードまで自前で組むしか無かったの、だからmp4ファイルの
構造を読むmp4ParserもH.264をデコードするlinaH264も
既存のデコーダーを借りずに最初から組んだの、対応するのは
H.264 Constrained BaselineだけでMainもHighもCABACも
Bフレームも対象外なの、動画は同梱の `makeBaselineMp4.py`
でBaselineへ変換してから再生するの、音声もSpresenseの
AudioClassで出せるMP3 (32kHz mono) へ変換するの、
AACのままでは音が出ないの。

### MP4DECあればいんぢゃね？

デコーダーが出来たところでプレイヤーの中へ埋め込むのでは
なく別ファイルのデコーダーとして切り分けたの、Sonyの
MP3DECが `BIN/MP3DEC` に置かれて読み込まれるのと同じ
置き方で `BIN/MP4DEC` に置くの、これが目玉なの、置き場所は
microSD (`/mnt/sd0/BIN`) でもSPI-Flash (`/mnt/spif/BIN`)
でもいいの、初回だけ `mp4_dec_installer` を焼いて入れるの、
別ファイルにしたから液晶が無くてもデコーダー単体で使えるの、
mp4そのものを流すのではなくSpresense側でデコード済みの絵を
出す形だからストリーミングへも流せるの。

### 結合

最後にMP4DECの出す絵をB-Stem4CM01Display (ILI9341、
320x240) へ描いて音声はMP3をSonyの `MP3DEC` で再生する
形に結合したの、絵は画角を保って320x240へ収めるの、
320x240へ引き伸ばさないの、実機では160x90で14.0fps表示、
240x136で6.4〜7.1fpsまで出たの、律速は描画よりデコード側
なの、再生できるのは幅320までを目安にしてね、640以上は
メモリ不足で再生できないの。

## 動画

（動画URLをここに貼る）

## 使い方

**Tools > Memory > 1152 Kbyte にしてね。**
1536 KbyteではAudio用タイルが残らなくて音が出ないの。

### 用意するもの

- Spresense本体＋拡張ボード、microSDカード (FAT32)
- B-Stem4CM01Display (ILI9341)、配線は拡張ボードの標準SPI配置
  (D13=SCK、D12=MISO、D11=MOSI、D10=CS、D9=DC、D8=RESET)
- Arduino IDE、ライブラリはLovyanGFXを入れておいてね
- 変換にffmpeg / ffprobe (PATHに入れておいてね)

### 動画を作る

同梱の `makeBaselineMp4.py` で変換するの、映像はH.264
Constrained Baseline、音声はMP3 32kHz mono、15fpsになるの、
FI/FOもこのpyが最初・最後のフレームに合わせて焼き込むの。

```
py makeBaselineMp4.py in.mp4 sample.160.mp4
py makeBaselineMp4.py in.mp4 sample.320.mp4
py makeBaselineMp4.py in.mp4 sample.mp4
```

出力名の160 / 240 / 320で幅が決まるの、画角は入力に
合わせるの (16:9なら160x90、320x180)、出来たmp4を
microSDのルートへ置くの、ファイル名は `sample.mp4` か
`sample.*.mp4` (例: `sample.160.mp4`) にしてね、それ以外は
拾わないの、再生時の幅はファイル名ではなくmp4の中身から
読むの。

### MP4DECとMP3DECを入れる

どちらも `BIN/` に入れるの、置き場所はmicroSD
(`/mnt/sd0/BIN`) でもSPI-Flash (`/mnt/spif/BIN`) でも
いいの、`MP4DEC` は初回だけ
`mp4_dec_installer/mp4_dec_installer.ino` を焼いて
シリアルモニタ (115200) で `1` (SD Card) か `2`
(SPI-Flash) を入力して `Done. verify=OK` を確認してね、
`MP3DEC` はSony製で同梱していないの、Arduino IDEの
Spresenseサンプル `mp3_dec_installer` を1回焼いて
SPI-FlashかmicroSDへ入れておいてね、無いと映像だけになるの。

### 再生する

`spreMp4Player.ino` を焼くの、シリアルモニタ (115200) で
起動表示と `MP4DEC loaded .../BIN/MP4DEC ...` を確認するの、
SDルートの `sample.*.mp4` を一覧表示して既定で `sample.mp4`
(無ければ先頭) を再生するの、再生中はシリアルで切り替えるの、
`1`〜`9` で一覧の番号のファイルへ切り替えて `a` で音の
ON/OFFなの、液晶左下に `[*] 14.0 fps (160x90 => 320x180)`
の形でfpsと解像度が出るの、音声の抽出中はカラーバーと
`extracting...` が出るの。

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
