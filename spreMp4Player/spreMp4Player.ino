#include "mp4player.hpp"
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("spreMp4Player ver109 lcd+audio only lcd=BIN/ILI9341(selfMadeSpiDirect60MHzDmaProgressivePanel99.9Hz) decoder=BIN/MP4DEC fast=hiddenPLT,nalDirect,bitInline rgb565BE full320x240 fps=lcd+serial audio=MP3/WAV dsp=spif/sd0 fifo=61440 preload=fill feed=topup audioTmp=spifCache extract=colorbars+dialogBarMin500ms bar=playTopOverlay audioRecover=1 key=immediateStop sync=keyframe mem1152KB");
  DBGLN("decoder=BIN/MP4DEC (linaMp4Decoder self-made) on Spresense");
  uint32_t bootT0 = millis();
  if (!SD.begin()) { Serial.println("SD error"); return; }
  Serial.printf("boot SD.begin ms=%u\n", (unsigned)(millis() - bootT0));

  DBGLN("ili9341 load (BIN/ILI9341, SPI4 direct+DMA)...");
  uint32_t iliT0 = millis();
  bool iliOk = ili9341LoadAny(&ili9341Host, &ili9341Loaded);
  Serial.printf("boot ILI9341 load ms=%u ok=%d\n",
                (unsigned)(millis() - iliT0), iliOk ? 1 : 0);
  if (!iliOk) {
    Serial.printf("ILI9341 load failed: %s\n", ili9341Loaded.error);
    Serial.println("run mp4_dec_installer.ino, input 1 or 2, check Done/verify");
    return;
  }
  ili9341 = ili9341Loaded.api;
  Serial.printf("ILI9341 loaded %s reloc=%u init=%u heap free=%u\n",
                ili9341Loaded.path, (unsigned)ili9341Loaded.relocCount,
                (unsigned)ili9341Loaded.initCount,
                (unsigned)mallinfo().fordblks);
  if (ili9341->width != 320 || ili9341->height != 240) {
    Serial.printf("ILI9341 size %dx%d unsupported (320x240 only)\n",
                  ili9341->width, ili9341->height);
    ili9341 = nullptr;
    return;
  }
  uint32_t iliBeginT0 = millis();
  bool iliBeginOk = ili9341->begin();
  Serial.printf("boot ILI9341 begin ms=%u ok=%d\n",
                (unsigned)(millis() - iliBeginT0), iliBeginOk ? 1 : 0);
  if (!iliBeginOk) {
    Serial.println("ili9341 begin failed");
    ili9341 = nullptr;
    return;
  }
  ili9341->drawColorBars();
  ili9341->present();
  DBGLN("lcd color test done: red/green/blue/white");
  uint32_t decT0 = millis();
  bool decOk = mp4DecLoadAny(&mp4Host, &mp4dec);
  Serial.printf("boot MP4DEC load ms=%u ok=%d\n",
                (unsigned)(millis() - decT0), decOk ? 1 : 0);
  if (!decOk) {
    Serial.printf("MP4DEC load failed: %s\n", mp4dec.error);
    Serial.println("run mp4_dec_installer.ino, input 1 or 2, check Done/verify");
    return;
  }
  api = mp4dec.api;
  Serial.printf("MP4DEC loaded %s abi=%u reloc=%u init=%u heap free=%u\n",
                mp4dec.path, (unsigned)mp4dec.version,
                (unsigned)mp4dec.relocCount,
                (unsigned)mp4dec.initCount,
                (unsigned)mallinfo().fordblks);
  uint32_t collectT0 = millis();
  collectMp4Files();
  Serial.printf("boot collect ms=%u files=%d\n",
                (unsigned)(millis() - collectT0), presentCount);
  if (presentCount > 0)
    snprintf(mp4Path, sizeof(mp4Path), "%s", mp4List[defaultFile]);
  DBG("file=%s\n", mp4Path);
  if (!openSelectedFile()) return;
  Serial.printf("serial: 1-%d=file a=audio d=debug\n", presentCount);
}
void loop() {
  pollSerial();
  loopAudio();
  loopVideo();
  loopCount++;
  if (!lastBeatMs) lastBeatMs = millis();
  if (millis() - lastBeatMs >= 1000) {
    lastBeatMs = millis(); fpsUpdated = false;
    int resDiv = dinfo.width > 320 ? 2 : 1;
    int resSrcW = (int)dinfo.width / resDiv;
    int resSrcH = (int)dinfo.height / resDiv;
    if (resSrcW > 320) resSrcW = 320;
    if (resSrcH > 240) resSrcH = 240;
    int resOutW = 0, resOutH = 0, resOutX = 0, resOutY = 0;
    lcdGeometry(resSrcW, resSrcH, videoAvailH(),
                resOutX, resOutY, resOutW, resOutH);
    DBG("lcd fps=%d.%d res=%ux%u=>%dx%d frame %u dec=%ums draw=%ums behind=%d skip=%u audioFeed=%u fifo=%u loop=%u heap=%u\n",
                  fps10 / 10, fps10 % 10,
                  (unsigned)dinfo.width, (unsigned)dinfo.height,
                  resOutW, resOutH, (unsigned)dinfo.decodedCount,
                  (unsigned)lastDecMs, (unsigned)lastDrawMs,
                  (int)lastBehind, (unsigned)syncSkipCount,
                  (unsigned)audioFeedCount, (unsigned)audioFifoLevel(),
                  (unsigned)loopCount,
                  (unsigned)mallinfo().fordblks);
  }
}
