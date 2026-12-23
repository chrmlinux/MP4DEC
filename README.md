![ありがとう Spresense](img/videoThumb.svg)

# spreMp4Player

[English](README.en.md)

## 最後の最後のご奉公

こんにちわっリナちゃん　X@chrmlinux03　です

最後の最後のご奉公 Spresenseでmp4再生するよっ


映像は私が組んだデコーダー `MP4DEC` でSpresense側でデコードして

B-Stem4CM01Display (ILI9341、320x240) へ出す

音声はMP3をSony製 `MP3DEC` で再生

Spresenseにmp4再生機能は無いから作った話🚬


# 経緯

## 最初から組む

Spresenseでmp4を再生するには

mp4読み取りから映像デコードまで

自前で組むしか無かった

だからmp4構造を読むmp4Parserも

H.264をデコードするlinaH264も

既存デコーダーを借りずに最初から組んだ


対応はH.264 Constrained Baselineだけ

MainもHighもCABACもBフレームも対象外

動画は同梱 `makeBaselineMp4.py` で

Baselineへ変換してから再生する

音声もSpresense AudioClassで出し

MP3 (32kHz mono) へ変換する

AACのままでは音が出ない


## MP4DECあればいんぢゃね？

デコーダーが出来たところでプレイヤーへ埋め込まず

別ファイルデコーダーとして切り分けた(ABI)

Sony MP3DECが `BIN/MP3DEC` に置かれて

読み込まれる置き方と同じで

`BIN/MP4DEC` に置く

置き場所はmicroSD (`/mnt/sd0/BIN`) でも

SPI-Flash (`/mnt/spif/BIN`) でもいい

初回だけ `mp4_dec_installer` を焼いて入れる


別ファイルにしたから液晶が無くても

デコーダー単体で使える

mp4そのものは流さず

Spresense側でデコード済み絵を出す形だから

ストリーミングへも流せる

何故？決まってるカッコイイから(謎


## 結合

MP4DECが出す絵を

B-Stem4CM01Display (ILI9341、320x240) へ描いて

音声はMP3をSony製 `MP3DEC` で再生する形に結合した

絵は画角を保って320x240へ収める

320x240へ引き伸ばさない

実機では160x90で14.0fps表示

240x136で6.4〜7.1fpsまで出た

遅いのは描画よりデコード側

再生は幅320までが目安

640以上はメモリ不足で再生できないっぽい


## 音はどこで出て来るの？

![構成図](img/structure.svg)

mp4には映像と音声が

別サンプルで入ってる

映像はMP4DECがデコードして絵にする

音声はMP3で入ってる

MP3を取り出すのはプレイヤー側スケッチ

![MP3抽出の流れ](img/audioExtract.svg)

再生を始める時と

ファイルを切り替える時に

スケッチ `setupAudio()` が動く

液晶にカラーバーと

`extracting...` が出てる間がそれ

`extractAudio()` が

MP4DEC入口 `audioSample()` を呼んで

音声サンプルを1個ずつ受け取る

受け取ったMP3を

そのまま全部つないでtmpファイルへ書き出す

置き場所はまずSPI-Flash

`/mnt/spif/spreMp4Audio.tmp`

入らなかった時だけ

microSD `/mnt/sd0/spreMp4Audio.tmp`

へ逃がす

書き終わったら

MP4DEC側音声サンプルは解放する

15秒動画で抽出は実機2,089ms

AAC mp4はここで止まる

AudioClassはMP3とWAVしか出せないから

映像だけにから変換時に

MP3 32kHz monoへしておく

WAVで入ってる場合は

先頭にRIFFヘッダを付けて

tmpへ書く形にもしてある

抽出が終わったら `startAudio()` が

tmpファイルを開き直して

6144バイトずつ

`writeFrames()` で

AudioClass FIFOへ流し込む

FIFOは61440バイト

最初に溜めてから再生を始めて

再生中は減った分を補充し続ける

デコードはSony製 `MP3DEC`

置き場所は `BIN/` で

SPI-Flashが無ければmicroSDを探す

音に映像が追いつかなくなったら

キーフレームまで飛んで追いつく

絵と音はスケッチが両方持って同じ時計で回す

# 動画

<a href="https://vimeo.com/1256965043" target="_blank" rel="noopener noreferrer"><img src="img/videoThumb.svg" alt="ありがとう Spresense"></a>

w=160

<a href="https://vimeo.com/1257340803" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797076-8f98f3ae5abc76880b6c751d35dd50ed49b2695537d9162d6d94f632193ba90c-d_640x360?region=us" alt="160"></a>

w=240

<a href="https://vimeo.com/1257340801" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797232-d188644edcafd7a2002bec74075f1e5e5c54385b44dc8c6ab25326c71c1864e8-d_640x360?region=us" alt="240"></a>

w=320

<a href="https://vimeo.com/1257340804" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797206-fcd7d7d0e813248b1997d44672642d59bf7134a4009de46d2c1ee4486fa28af6-d_640x360?region=us" alt="320"></a>

w=320(Bad Apple)

<a href="https://vimeo.com/1257340841" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797290-5fc2459520e0f200553bd3376e6a959b30ff9d9b222d3d8e1a504a539b9fb521-d_640x360?region=us" alt="320(Bad Apple)"></a>

w=320(映画トレーラー風）

<a href="https://vimeo.com/1257340802" target="_blank" rel="noopener noreferrer"><img src="https://i.vimeocdn.com/video/2240797321-bd83806fff0ebd5ea530f6d74dc210fb4a113eb4e9b1e59eaff9e6bf9f943963-d_640x360?region=us" alt="320(映画トレーラー風）"></a>

# 使い方

一番簡単な再生は [readme.simple.md](readme.simple.md)
`sample.320.mp4` を渡すだけのcodeが
`examples/simplePlayer/simplePlayer.ino` にあります

自分でプレイヤーを書く時は [readme.abi.md](readme.abi.md)
`BIN/MP4DEC` と `BIN/ILI9341` のABIマニュアルです

**Tools > Memory > 1152 Kbyte にする**
1536 KbyteではAudio用タイルが残らなくて音が出ない

## 用意するもの

- Spresense本体＋拡張ボード、microSDカード (FAT32)
- B-Stem4CM01Display (ILI9341)
  配線は拡張ボード標準SPI配置
  (D13=SCK、D12=MISO、D11=MOSI、D10=CS、D9=DC、D8=RESET)
- Arduino IDE、ライブラリは要らない
  液晶は自作ILI9341 SPI直接＋DMA
- 変換にffmpeg / ffprobe (PATHに入れる)

## 動画を作る

同梱 `makeBaselineMp4.py` で変換する
映像はH.264 Constrained Baseline
音声はMP3 32kHz mono、15fpsになる
FI/FOもこのpyが最初・最後フレームに合わせて焼き込む

```
py makeBaselineMp4.py in.mp4 sample.160.mp4
py makeBaselineMp4.py in.mp4 sample.320.mp4
py makeBaselineMp4.py in.mp4 sample.mp4
```

出力名160 / 240 / 320で幅が決まる
画角は入力に合わせる (16:9なら160x90、320x180)
出来たmp4をmicroSDルートへ置く
ファイル名は `sample.mp4` か `sample.*.mp4`
(例: `sample.160.mp4`) にする
それ以外は拾わない
再生時幅はファイル名ではなくmp4中身から読む

## MP4DECとILI9341とMP3DECを入れる

どれも `BIN/` に入れる
置き場所はmicroSD (`/mnt/sd0/BIN`) でも
SPI-Flash (`/mnt/spif/BIN`) でもいい

`MP4DEC` と `ILI9341` は初回だけ
`spreMp4Player/mp4_dec_installer/mp4_dec_installer.ino` を焼いて
両方まとめて入れる
シリアルモニタ (115200) で
`1` (SD Card) か `2` (SPI-Flash) を入力して
`Done. verify=OK` を確認する

`MP3DEC` はSony製で同梱していない
Arduino IDE Spresenseサンプル
`mp3_dec_installer` を1回焼いて
SPI-FlashかmicroSDへ入れる
無いと映像だけになる

## 再生する

`spreMp4Player/spreMp4Player.ino` を焼く
シリアルモニタ (115200) で起動表示と
`MP4DEC loaded .../BIN/MP4DEC ...` と
`ILI9341 loaded .../BIN/ILI9341 ...` を確認する

SDルート `sample.*.mp4` を一覧表示して
既定で `sample.mp4` (無ければ先頭) を再生する

再生中はシリアルで切り替える
`1`〜`9` で一覧番号ファイルへ切り替え
`a` で音ON/OFF

液晶左下に `[*] 14.0 fps (160x90 => 320x180)` で
fpsと解像度が出る
音声抽出中はカラーバーと `extracting...` が出る

## ファイル

| ファイル | 役割 |
|---|---|
| `spreMp4Player/spreMp4Player.ino` | 本体 (setupとloopだけ) |
| `examples/simplePlayer/simplePlayer.ino` | 一番簡単な再生 (`sample.320.mp4` だけ) |
| `examples/simplePlayer/mp4_dec_installer/mp4_dec_installer.ino` | MP4DECとILI9341をSD / SPI-Flashへ入れる |
| `spreMp4Player/mp4player.hpp` | プレイヤー本体全部 |
| `spreMp4Player/makeBaselineMp4.py` | 動画変換 (Baseline + MP3、FI/FO焼き込み、CYD向け8kHz mono選択肢あり) |
| `spreMp4Player/mp4_dec_installer/mp4_dec_installer.ino` | MP4DECとILI9341をSD / SPI-Flashへ入れる |
| `spreMp4Player/mp4_dec_installer/mp4DecAbi.hpp` / `mp4DecLoader.hpp` | MP4DEC入口と読み込み |
| `spreMp4Player/mp4_dec_installer/ili9341Abi.hpp` / `ili9341Loader.hpp` | ILI9341入口と読み込み |
| `spreMp4Player/mp4_dec_installer/MP4DEC.c` / `MP4DEC.h` | MP4DECバイナリ (テキスト形式) |
| `spreMp4Player/mp4_dec_installer/ILI9341.c` / `ILI9341.h` | ILI9341バイナリ (テキスト形式、自作SPI直接＋DMA) |

## 画面もBINで ILI9341(ABI)

画面も別ファイルにした

`BIN/ILI9341`

CYDもSpresenseも液晶はILI9341だから

名前は `ILI9341`

プレイヤーは薄くして

デコーダーは `BIN/MP4DEC`

画面は `BIN/ILI9341`

どちらもBINから読み込む

installerは両方まとめて入れる

![BIN/](img/bin.svg)

`MP3DEC` `MP3ENC` `SRC` `WAVDEC` はSONY標準で同梱してない

`SRC` はサンプルレートコンバーター

`MP4DEC` と `ILI9341` がこの作品

## ABIは約束


ABIはプレイヤーとBINの中身が交わす約束

関数の⼀覧と引数の形

CYDとSpresenseで約束を同じにすれば

プレイヤーは同じで

BINの中身だけ基板ごとに替える

MP4DECにもABIがあって

ILI9341にもABIがある

ILI9341側はinit、画面寸法、ストリップ描画

fillRect、カラーバー、extractingダイアログ

文字、fps表示

versionも持ってる

約束が合わなければ読み込まない

## Tears of Steel 12分

Tears of Steel 12分を
320x134で再生した
14.9 fps

Tears of Steel
<a href="http://mango.blender.org/" target="_blank" rel="noopener noreferrer">http://mango.blender.org/</a>

Blender Foundation
CC BY

# さいごに

SPRESENSE 4年間まじでお世話になりました

