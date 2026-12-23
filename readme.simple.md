# readme.simple

一番簡単な再生です

microSDルートに `sample.320.mp4` を置いて

`examples/simplePlayer/simplePlayer.ino` を焼くと

動画が再生できます

## 先に1回だけ

- Arduino IDEで **Tools > Memory > 1152 Kbyte** にする
- `examples/simplePlayer/mp4_dec_installer/mp4_dec_installer.ino` を焼いて
  `BIN/MP4DEC` と `BIN/ILI9341` を入れる
  シリアルモニタ (115200) で `1` (SD Card) か `2` (SPI-Flash) を入力して
  `Done. verify=OK` を確認する
- 音を出すならSony製 `MP3DEC` も `BIN/` に入れる
  Arduino IDE Spresenseサンプル `mp3_dec_installer` を1回焼く
  無いと映像だけになります
- 動画は同梱 `spreMp4Player/makeBaselineMp4.py` で変換する
  H.264 Constrained Baseline、音声はMP3 32kHz monoになります

```
py makeBaselineMp4.py in.mp4 sample.320.mp4
```

出来た `sample.320.mp4` をmicroSDルートへ置く

配線と詳しい使い方は [README.md](README.md) を見てください

## code

`examples/simplePlayer/simplePlayer.ino` です
同じフォルダの `mp4player.hpp` と `mp4_dec_installer/` も一緒に使います

```cpp
#include "mp4player.hpp"

void setup() {
  Serial.begin(115200);
  delay(500);
  if (!SD.begin()) { Serial.println("SD error"); return; }
  if (!ili9341LoadAny(&ili9341Host, &ili9341Loaded)) {
    Serial.println(ili9341Loaded.error);
    return;
  }
  ili9341 = ili9341Loaded.api;
  if (!ili9341->begin()) { Serial.println("ili9341 begin failed"); return; }
  ili9341->drawColorBars();
  ili9341->present();
  if (!mp4DecLoadAny(&mp4Host, &mp4dec)) {
    Serial.println(mp4dec.error);
    return;
  }
  api = mp4dec.api;
  snprintf(mp4Path, sizeof(mp4Path), "sample.320.mp4");
  openSelectedFile();
}

void loop() {
  loopAudio();
  loopVideo();
}
```

終わったら最初から繰り返します

ファイル切り替えもシリアル操作もありません
`sample.320.mp4` だけを再生します
