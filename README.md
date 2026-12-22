![ありがとう Spresense](img/videoThumb.svg)

# spreMp4Player

## 最後の最後のご奉公

こんにちわっリナちゃん　X@chrmlinux03　です

最後の最後のご奉公 Spresenseでmp4再生するよっ

映像は私が組んだデコーダー `MP4DEC` でSpresense側でデコードして

B-Stem4CM01Display (ILI9341、320x240) へ出す

音声はMP3をSony製 `MP3DEC` で再生

って言うかSpresenseでmp4なんて

マジで普通は出来ないぢゃん　誰も作ってないから💦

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

音声もSpresense AudioClassで出せる

MP3 (32kHz mono) へ変換する

AACのままでは音が出ないもんね💦

## MP4DECあればいんぢゃね？

デコーダーが出来たところで

プレイヤーへ埋め込まず

別ファイルデコーダーとして切り分けた

mp3 と同じようにつかえた方がカッコイイもんね💕

Sony MP3DECが `BIN/MP3DEC` に置かれて

読み込まれる置き方と同じで

`BIN/MP4DEC` に置く

これが目玉💕世界初💕快挙💕

置き場所はmicroSD (`/mnt/sd0/BIN`) でも

SPI-Flash (`/mnt/spif/BIN`) でもいい

初回だけ `mp4_dec_installer` を焼いて入れる

別ファイルにしたから液晶が無くても

デコーダー単体で使える

mp4そのものは流さず

Spresense側でデコード済み絵を出す形だから

ストリーミングへも流せるぢゃん

## 結合

最後にMP4DECが出す絵を

B-Stem4CM01Display (ILI9341、320x240) へ描いて

音声はMP3をSony製 `MP3DEC` で再生する形に結合した

絵は画角を保って320x240へ収める

320x240へ引き伸ばさない

実機では160x90で14.0fps表示

240x136で6.4〜7.1fpsまで出た

律速は描画よりデコード側

再生は幅320までが目安

640以上はメモリ不足で再生できない💦

## 音はどこで出て来るの？

![構成図](img/structure.svg)

mp4には映像と音声が

別サンプルで入ってる

映像はMP4DECがデコードして絵にする

音声はMP3で入ってる

じゃあMP3は誰が取り出すの？

MP4DECぢゃない

プレイヤー側スケッチなの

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

そのまま全部つないで

tmpファイルへ書き出す

置き場所はまずSPI-Flash

`/mnt/spif/spreMp4Audio.tmp`

入らなかった時だけ

microSD `/mnt/sd0/spreMp4Audio.tmp`

へ逃がす

書き終わったら

MP4DEC側音声サンプルは解放する

15秒動画で抽出は実機2,089ms

待つのは最初だけ

AAC mp4はここで止まる

AudioClassはMP3とWAVしか出せないから

映像だけになる💦

だから変換時に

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

つまり結合って

絵と音、二つの道を

スケッチが両方抱えて

同じ時計で回す事

※そう　相対性理論👉

# 動画

[![ありがとう Spresense](img/videoThumb.svg)](https://vimeo.com/1256965043)

# 使い方

**Tools > Memory > 1152 Kbyte にする**
1536 KbyteではAudio用タイルが残らなくて音が出ない

## 用意するもの

- Spresense本体＋拡張ボード、microSDカード (FAT32)
- B-Stem4CM01Display (ILI9341)
  配線は拡張ボード標準SPI配置
  (D13=SCK、D12=MISO、D11=MOSI、D10=CS、D9=DC、D8=RESET)
- Arduino IDE、ライブラリはLovyanGFX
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

## MP4DECとMP3DECを入れる

どちらも `BIN/` に入れる
置き場所はmicroSD (`/mnt/sd0/BIN`) でも
SPI-Flash (`/mnt/spif/BIN`) でもいい

`MP4DEC` は初回だけ
`mp4_dec_installer/mp4_dec_installer.ino` を焼いて
シリアルモニタ (115200) で
`1` (SD Card) か `2` (SPI-Flash) を入力して
`Done. verify=OK` を確認する

`MP3DEC` はSony製で同梱していない
Arduino IDE Spresenseサンプル
`mp3_dec_installer` を1回焼いて
SPI-FlashかmicroSDへ入れる
無いと映像だけになる💦

## 再生する

`spreMp4Player.ino` を焼く
シリアルモニタ (115200) で起動表示と
`MP4DEC loaded .../BIN/MP4DEC ...` を確認する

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
| `spreMp4Player.ino` | 本体 |
| `ili9341Lcd.hpp` | 液晶 (LovyanGFX、ILI9341) |
| `mp4DecAbi.hpp` / `mp4DecLoader.hpp` | MP4DEC入口と読み込み |
| `mp4_dec_installer/` | MP4DECをSD / SPI-Flashへ入れる |
| `makeBaselineMp4.py` | 動画変換 (Baseline + MP3、FI/FO焼き込み) |

## Tears of Steel 12分

Tears of Steel 12分を
320x134で再生した
14.9 fps

Tears of Steel
http://mango.blender.org/

Blender Foundation
CC BY

# さいごに
SONYさんから 是非ソースを 
と言われるまで

ソースコードは非公開
4年間お世話になりました

かしこ

