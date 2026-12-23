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
