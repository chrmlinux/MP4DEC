# spreMp4Player ver109

Spresenseでmp4を再生する。映像は自作デコーダー `MP4DEC` で
Spresense側でデコードし、画面ドライバ `ILI9341` で
B-Stem4CM01Display (ILI9341、320x240) へ出す。
音声はMP3をSonyの `MP3DEC` で再生する。
プレイヤー本体は薄く、デコーダーは `BIN/MP4DEC`、画面は
`BIN/ILI9341` に分かれている。

**Tools > Memory > 1152 Kbyte にすること。**
1536 KbyteではAudio用タイルが残らず、音が出ない。

## 用意するもの

- Spresense本体＋拡張ボード、microSDカード (FAT32)
- B-Stem4CM01Display (ILI9341)。配線は拡張ボードの標準SPI配置
  (D13=SCK、D12=MISO、D11=MOSI、D10=CS、D9=DC、D8=RESET)
- Arduino IDE (Spresenseボードパッケージ。追加ライブラリは不要)
- 変換にffmpeg / ffprobe (PATHに入れておく)

## 動画を作る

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
- `sample.mp4` のように幅が無い名前では幅320になる。
  第3引数で幅を指定してもよい: `py makeBaselineMp4.py in.mp4 sample.mp4 240`
- 再生できるのは幅320までを目安にすること。640以上はメモリ不足で
  再生できない (画面に無理と表示して、再生できるファイルへ戻る)。

出来たmp4をmicroSDのルートへ置く。ファイル名は `sample.mp4` か
`sample.*.mp4` (例: `sample.160.mp4`) にすること。それ以外は拾わない。

## MP4DECとILI9341とMP3DECを入れる

どれも `BIN/` に入れる。置き場所はmicroSD (`/mnt/sd0/BIN`) でも
SPI-Flash (`/mnt/spif/BIN`) でもよい。

- `MP4DEC` と `ILI9341`: `mp4_dec_installer/mp4_dec_installer.ino` を
  焼き、シリアルモニタ (115200) で `1` (SD Card) か `2` (SPI-Flash) を
  入力し、`MP4DEC` と `ILI9341` の両方で `Done. verify=OK` を確認する。
  ver109では `MP4DEC` が変わっている (ABI v4) ので、installerを
  焼き直して `MP4DEC` を入れ直すこと。`ILI9341` は変わっていない。
  古い `MP4DEC` (ABI v3以下) のままだと、プレイヤーは起動時に
  `MP4DEC load failed: ... old ABI v3 (need v4, run mp4_dec_installer)`
  と出して止まる。その場合は上のinstaller手順で入れ直すこと。
  SPI-FlashとmicroSDの両方に古いものが残っている場合は、
  どちらかへ入れ直せば新しい方を読む。
- `MP3DEC` (Sony製、同梱していない): Arduino IDEのSpresenseサンプル
  `mp3_dec_installer` を1回焼いて、SPI-FlashかmicroSDへ入れておく。
  無いと映像だけになる。

## 再生する

1. `spreMp4Player.ino` を焼く。
2. シリアルモニタ (115200) で `spreMp4Player ver109 ...` と
   `ILI9341 loaded .../BIN/ILI9341 ...` と
   `MP4DEC loaded .../BIN/MP4DEC abi=4 ...` を確認する。
   `abi=4` でない、または `MP4DEC load failed: ... old ABI ...` と
   出たら、`BIN/MP4DEC` が古い。上のinstaller手順で入れ直すこと。
   `ILI9341 load failed: ...` と出たら、`BIN/ILI9341` が入っていない。
   上のinstaller手順で入れること。
3. SDルートの `sample.*.mp4` を一覧表示し、既定で `sample.mp4`
   (無ければ先頭) を再生する。選択待ちは無い。
4. 再生中、シリアルで切り替える。
   - `1`〜`9`: 一覧の番号のファイルへ切り替える
     (切り替えるたびにSDを見直すので、入れ替えたファイルも拾う)
   - `a`: 音のON/OFF
   - `d`: デバッグ表示 (fps等) のON/OFF。既定はOFF
5. デバッグ表示ONの時、液晶左下に `[*] 14.0 fps (160x90 => 320x180)`
   の形でfpsと解像度が絵へ重なって出る。デバッグ表示で絵は
   縮まない。動画の最後 (1周) に平均fpsが出る。
6. 画面最上部4行に再生バーが出る。緑の長さが動画全体に対する
   現在位置である。320x240の動画は320x240全画面で出し、
   再生バーとfps表示は絵へ重ねる。他の大きさは比率を保って
   再生バーの下へ収める。69分30秒の動画 (映像62,553フレーム、
   音声115,842フレーム) も再生できる。サンプル表は全部を
   メモリへ載せず、必要な分だけファイルから読む。

`1`〜`9` を入力すると再生を直ぐ止め、カラーバーとファイル名・
抽出バーが出てから切り替える。短い動画や音声キャッシュ再利用でも
バーは最低500ms出る。切り替え中に `1`〜`9` を入力すると今の
切り替えを止めてそのファイルへ移り、`d` はその場で効く。
音声の抽出中はカラーバーと `extracting...` が出る。抽出した音声は
SPI-Flash (入らない時はSD) にtmpとして残り、同じファイルでは
立ち上げ時も切り替え時も再利用して抽出しない。今のファイル以外の
音声tmp (`spreMp4Audio.*.tmp`) は、spifとSDの両方から消す。
削除は再生開始後に別スレッドで行う (spifの大きなtmp削除は
容量に比例して時間が掛かるため、再生開始を待たせない)。
ver101で音声キャッシュの名前の付け方が変わったので、初回だけ
再抽出になる。

## ファイル

| ファイル | 役割 |
|---|---|
| `spreMp4Player.ino` | setup / loop 本体 |
| `mp4player.hpp` | setup / loop 以外の全部 |
| `mp4_dec_installer/ili9341Abi.hpp` / `mp4_dec_installer/ili9341Loader.hpp` | ILI9341の入口と読み込み |
| `mp4_dec_installer/mp4DecAbi.hpp` / `mp4_dec_installer/mp4DecLoader.hpp` | MP4DECの入口と読み込み |
| `mp4_dec_installer/` | MP4DECとILI9341をSD / SPI-Flashへ入れる |
| `makeBaselineMp4.py` | 動画の変換 (Baseline + MP3、FI/FO焼き込み) |
