#pragma GCC optimize ("O3")
#include <SDHCI.h>
#include <Audio.h>
#include <malloc.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
SDClass SD;
#include "mp4DecLoader.hpp"
#include "ili9341Lcd.hpp"

static char mp4Path[64] = "sample.mp4";

struct SdReader {
  File f;
  uint64_t cur = ~0ULL;
  bool readAt(uint64_t pos, uint8_t* buf, uint32_t len) {

    if (cur != pos) {
      if (!f.seek((uint32_t)pos)) { cur = ~0ULL; return false; }
      cur = pos;
    }
    uint32_t done = 0;
    while (done < len) {
      uint32_t n = len - done;
      if (n > 2048) n = 2048;
      int got = f.read(buf + done, n);
      if (got <= 0) { cur = ~0ULL; return false; }
      done += (uint32_t)got;
      cur += (uint64_t)got;
    }
    return true;
  }
  uint64_t fileSize() { return f.size(); }
};
static SdReader reader;

struct SdRefStore {
  File f;
  uint32_t slotBytes = 0;
  bool opened = false;
  void setSlotBytes(uint32_t n) { slotBytes = n; }
  bool openFile() {
    f = SD.open("linaRef.tmp", FILE_WRITE);
    opened = (bool)f;
    return opened;
  }
  bool writePic(int slot, const uint8_t* data, size_t n) {
    if (!opened || !slotBytes) return false;
    if (!f.seek((uint32_t)slot * slotBytes)) return false;
    size_t done = 0;
    while (done < n) {
      size_t chunk = n - done;
      if (chunk > 4096) chunk = 4096;
      if (f.write(data + done, chunk) != chunk) return false;
      done += chunk;
    }
    return true;
  }
  bool readWindow(int slot, size_t offset, uint8_t* dst, size_t n) {
    if (!opened || !slotBytes) return false;
    if (!f.seek((uint32_t)slot * slotBytes + (uint32_t)offset)) return false;
    size_t done = 0;
    while (done < n) {
      int got = f.read(dst + done, n - done);
      if (got <= 0) return false;
      done += (size_t)got;
    }
    return true;
  }
};
static SdRefStore refStore;

static Mp4DecLoaded mp4dec;
static const Mp4DecApi* api = nullptr;
static void* decoder = nullptr;
static Mp4DecInfo dinfo;
static void refreshInfo() { if (api && decoder) api->info(decoder, &dinfo); }
static ili9341Lcd lcd;
static bool decoderReady = false;
static bool haveFrame = false;
static uint16_t stripBuf[320 * 16];
static uint16_t srcStripBuf[320 * 16];
static int fps10 = 0;
static uint32_t fpsWindowStart = 0, fpsWindowCount = 0;
static bool fpsUpdated = false;
static AudioClass* audio = nullptr;
static FILE* audioFp = nullptr;
static bool audioOk = false, audioFailed = false, audioOn = true;

static const char* AUDIO_TMP_FLASH = "/mnt/spif/spreMp4Audio.tmp";
static const char* AUDIO_TMP_SD = "/mnt/sd0/spreMp4Audio.tmp";
static const char* audioTmpPath = AUDIO_TMP_FLASH;
static uint32_t audioExtractBytes = 0, audioExtractMs = 0;
static uint32_t playBaseMs = 0, playBaseFrame = 0;
static volatile bool audioAttention = false;
static volatile int audioAttentionCode = 0;
static uint32_t lastAudioMs = 0, audioFeedCount = 0;
static bool audioEof = false, audioStopped = false;
static uint32_t audioFeedIntervalMs = 768, audioFileSize = 0;

static const uint32_t AUDIO_FIFO_BYTES = 10 * 6144;
static const uint32_t AUDIO_CHUNK_BYTES = 6144;
static uint32_t audioFifoBytes = AUDIO_FIFO_BYTES;
static uint32_t audioBytesPerSec = 8000;
static uint32_t audioSuppliedBytes = 0, audioStartMs = 0;
static uint32_t audioDurMs = 0, syncSkipCount = 0;
static int32_t lastBehind = 0;
static uint32_t prevFrameIndex = 0, lastBeatMs = 0;
static uint32_t lastDecMs = 0, lastDrawMs = 0, loopCount = 0;
static void audioAttentionCb(const ErrorAttentionParam* p) {
  audioAttentionCode = p ? (int)p->error_code : 0;
  audioAttention = true;
}
static bool audioFail(const char* where, err_t e) {
  Serial.printf("audio %s error=%d, video only (Memory 1152KB for audio)\n",
                where, (int)e);
  audioOk = false; audioFailed = true; audioOn = false;
  if (audio) audio->stopPlayer(AudioClass::Player0);
  if (audioFp) { fclose(audioFp); audioFp = nullptr; }
  return false;
}
static void noteDisplayed() {
  uint32_t now = millis();
  if (!fpsWindowStart) fpsWindowStart = now;
  fpsWindowCount++;
  uint32_t el = now - fpsWindowStart;
  if (el >= 200)
    fps10 = (int)(fpsWindowCount * 10000 / el);
  if (el >= 1000) {
    fpsWindowStart = now; fpsWindowCount = 0; fpsUpdated = true;
  }
}
static void drawCurrentLcd() {
  if (!haveFrame) return;
  int div = dinfo.width > 320 ? 2 : 1;
  int srcW = (int)dinfo.width / div;
  int srcH = (int)dinfo.height / div;
  if (srcW > 320) srcW = 320;
  if (srcH > 240) srcH = 240;

  int w = 0, h = 0;
  fitLcdSize(srcW, srcH, w, h);
  int x = (320 - w) / 2, y = (240 - h) / 2;
  lcd.beginFrame(x, y, w, h);
  if (w == srcW && h == srcH) {
    for (int yy = 0; yy < h; yy += 16) {
      int rows = h - yy < 16 ? h - yy : 16;
      api->convertScaledRowsBE(decoder, yy, rows, w, div, stripBuf);
      lcd.pushStripRowsBE(w, rows, stripBuf);
    }
  } else {
    static int16_t xmap[320];
    for (int dx = 0; dx < w; dx++) xmap[dx] = (int16_t)(dx * srcW / w);
    for (int yy = 0; yy < h;) {
      int rows = h - yy < 16 ? h - yy : 16;
      int sy0 = yy * srcH / h;
      int sy1 = (yy + rows - 1) * srcH / h + 1;
      while (rows > 1 && sy1 - sy0 > 16) {
        rows--;
        sy1 = (yy + rows - 1) * srcH / h + 1;
      }
      api->convertScaledRowsBE(decoder, sy0, sy1 - sy0, srcW, div,
                               srcStripBuf);
      int prevSy = -1;
      for (int r = 0; r < rows; r++) {
        int sy = (yy + r) * srcH / h;
        uint16_t* dst = stripBuf + r * w;
        if (sy == prevSy) {
          memcpy(dst, dst - w, (size_t)w * sizeof(uint16_t));
        } else {
          if (w == srcW * 2)
            expandRow2x(srcStripBuf + (sy - sy0) * srcW, dst, srcW);
          else
            expandRowNearest(srcStripBuf + (sy - sy0) * srcW, dst, w, xmap);
          prevSy = sy;
        }
      }
      lcd.pushStripRowsBE(w, rows, stripBuf);
      yy += rows;
    }
  }
  lcd.endFrame();
  lcd.drawFps(fps10, (int)dinfo.width, (int)dinfo.height, w, h);
}
static bool startAudio();
static void loopAudio();

static void loopVideo() {
  if (!decoderReady) return;
  uint32_t now = millis();
  if (!playBaseMs) { playBaseMs = now; playBaseFrame = dinfo.frameIndex; }
  uint32_t target = playBaseFrame +
      (uint32_t)((uint64_t)(now - playBaseMs) * dinfo.fps100 / 100000);
  if (dinfo.frameIndex > target && haveFrame) return;

  lastBehind = (int32_t)target - (int32_t)dinfo.frameIndex;
  if (audioOk && audioOn && !audioStopped && lastBehind >= 8 &&
      target < dinfo.sampleCount &&
      api->seekKeyframeAtOrBefore(decoder, target)) {
    refreshInfo();
    syncSkipCount++;
    Serial.printf("sync skip to keyframe %u (target %u behind %d)\n",
                  (unsigned)dinfo.frameIndex, (unsigned)target,
                  (int)lastBehind);
    lastBehind = (int32_t)target - (int32_t)dinfo.frameIndex;
  }
  uint32_t t0 = millis();
  int decoded = 0;
  bool wrapped = false;
  while (dinfo.frameIndex <= target && decoded < 2) {
    int hw = 0, hh = 0;
    uint32_t beforeIdx = dinfo.frameIndex;
    bool decOk = api->decodeNext(decoder, &hw, &hh);
    refreshInfo();
    if (dinfo.frameIndex < beforeIdx) wrapped = true;
    if (!decOk) {
      Serial.printf("decode error: %s\n", dinfo.error);
      playBaseMs = millis(); playBaseFrame = dinfo.frameIndex;
      return;
    }
    haveFrame = true; decoded++;
    loopAudio();
    if (dinfo.decodedCount == 1)
      Serial.printf("first frame decoded %ux%u\n",
                    (unsigned)dinfo.width, (unsigned)dinfo.height);
  }

  if (!audioOk || !audioOn) {
    if (dinfo.frameIndex <= target) {
      playBaseMs = millis(); playBaseFrame = dinfo.frameIndex;
    }
  }
  lastDecMs = millis() - t0;
  t0 = millis();
  drawCurrentLcd();
  lastDrawMs = millis() - t0;
  noteDisplayed();
  if (dinfo.decodedCount <= 1)
    Serial.printf("first frame drawn dec=%ums draw=%ums\n",
                  (unsigned)lastDecMs, (unsigned)lastDrawMs);
  if (wrapped && audioOk && audioOn && !audioFailed) {

    Serial.println("video loop: restart audio");

    if (audio && !audioStopped) {
      err_t se = audio->stopPlayer(AudioClass::Player0);
      Serial.printf("audio stopPlayer err=%d (restart)\n", (int)se);
    }
    audioStopped = false;
    audioAttention = false;
    startAudio();
  }
  prevFrameIndex = dinfo.frameIndex;
}

static bool extractAudioTo(const char* path, uint32_t* outBytes) {
  unlink(path);
  FILE* out = fopen(path, "wb");
  if (!out) {
    Serial.printf("audio extract fopen %s errno=%d\n", path, errno);
    return false;
  }
  static uint8_t buf[8192];
  uint32_t total = 0;
  if (dinfo.audioCodec == 3) {
    uint32_t dataBytes = 0;
    for (uint32_t i = 0; i < dinfo.audioSampleCount; i++)
      dataBytes += api->audioSample(decoder, i, buf, sizeof(buf));
    uint8_t h[44] = {0};
    memcpy(h, "RIFF", 4); memcpy(h + 8, "WAVEfmt ", 8);
    uint32_t v; uint16_t u;
    v = 36 + dataBytes; memcpy(h + 4, &v, 4);
    v = 16; memcpy(h + 16, &v, 4);
    u = 1; memcpy(h + 20, &u, 2);
    u = (uint16_t)dinfo.audioChannels; memcpy(h + 22, &u, 2);
    v = dinfo.audioRate; memcpy(h + 24, &v, 4);
    v = dinfo.audioRate * dinfo.audioChannels * 2;
    memcpy(h + 28, &v, 4);
    u = (uint16_t)(dinfo.audioChannels * 2); memcpy(h + 32, &u, 2);
    u = 16; memcpy(h + 34, &u, 2);
    memcpy(h + 36, "data", 4); memcpy(h + 40, &dataBytes, 4);
    if (fwrite(h, 1, 44, out) != 44) { fclose(out); return false; }
    total += 44;
  }
  for (uint32_t i = 0; i < dinfo.audioSampleCount; i++) {
    uint32_t n = api->audioSample(decoder, i, buf, sizeof(buf));
    if (!n || fwrite(buf, 1, n, out) != n) {
      Serial.printf("audio extract write %s errno=%d at %u\n", path,
                    errno, (unsigned)total);
      fclose(out);
      return false;
    }
    total += n;
  }
  if (fclose(out) != 0) {
    Serial.printf("audio extract close %s errno=%d\n", path, errno);
    return false;
  }
  *outBytes = total;
  return true;
}
static bool extractAudio() {
  if (!dinfo.audioPresent) return false;
  uint32_t t0 = millis();
  audioTmpPath = AUDIO_TMP_FLASH;
  if (!extractAudioTo(audioTmpPath, &audioExtractBytes)) {
    Serial.println("audio extract flash failed, fallback SD");
    audioTmpPath = AUDIO_TMP_SD;
    if (!extractAudioTo(audioTmpPath, &audioExtractBytes)) return false;
  }
  audioExtractMs = millis() - t0;
  Serial.printf("audio extract tmp=%s bytes=%u ms=%u\n", audioTmpPath,
                (unsigned)audioExtractBytes, (unsigned)audioExtractMs);
  return true;
}

static uint32_t audioFifoLevel() {
  if (!audioStartMs) return audioSuppliedBytes;
  uint32_t elapsed = millis() - audioStartMs;
  uint64_t consumed = (uint64_t)elapsed * audioBytesPerSec / 1000;
  if (consumed >= audioSuppliedBytes) return 0;
  return audioSuppliedBytes - (uint32_t)consumed;
}
static bool feedAudioChunk() {
  static uint8_t buf[AUDIO_CHUNK_BYTES];
  int got = (int)fread(buf, 1, AUDIO_CHUNK_BYTES, audioFp);
  if (got <= 0) { audioEof = true; return false; }
  err_t e = audio->writeFrames(AudioClass::Player0, buf, (uint32_t)got);
  if (e != AUDIOLIB_ECODE_OK) { audioFail("writeFrames", e); return false; }
  audioSuppliedBytes += (uint32_t)got;
  audioFeedCount++;
  if ((uint32_t)got < AUDIO_CHUNK_BYTES) audioEof = true;
  return true;
}
static bool startAudio() {
  if (!audioOk || !audioOn || audioFailed || !audio) return false;
  if (audioFp) { fclose(audioFp); audioFp = nullptr; }
  audioFp = fopen(audioTmpPath, "rb");
  if (!audioFp) {
    Serial.printf("audio tmp fopen %s errno=%d\n", audioTmpPath, errno);
    return false;
  }
  fseek(audioFp, 0, SEEK_END);
  long sz = ftell(audioFp);
  fseek(audioFp, 0, SEEK_SET);
  audioFileSize = sz > 0 ? (uint32_t)sz : audioExtractBytes;

  if (dinfo.audioCodec == 3 && dinfo.audioRate && dinfo.audioChannels) {
    audioBytesPerSec = dinfo.audioRate * dinfo.audioChannels * 2;
  } else if (audioFileSize && audioDurMs) {
    audioBytesPerSec = (uint32_t)((uint64_t)audioFileSize * 1000 / audioDurMs);
  }
  if (!audioBytesPerSec) audioBytesPerSec = 8000;
  audioFeedIntervalMs = AUDIO_CHUNK_BYTES * 1000 / audioBytesPerSec;
  audioEof = false; audioStopped = false; audioAttention = false;
  audioSuppliedBytes = 0; audioStartMs = 0; audioFeedCount = 0;

  while (!audioEof &&
         audioSuppliedBytes + AUDIO_CHUNK_BYTES <=
             audioFifoBytes - 2 * AUDIO_CHUNK_BYTES) {
    if (!feedAudioChunk()) break;
    if (audioFailed) return false;
  }
  audioAttention = false;
  err_t e = audio->setVolume(0);
  if (e != AUDIOLIB_ECODE_OK) return audioFail("setVolume", e);
  e = audio->startPlayer(AudioClass::Player0);
  if (e != AUDIOLIB_ECODE_OK) return audioFail("startPlayer", e);
  playBaseMs = millis(); playBaseFrame = dinfo.frameIndex;
  audioStartMs = millis(); lastAudioMs = millis();
  Serial.printf("audio start codec=%d rate=%u ch=%u file=%u fifo=%u preload=%u feed=%ums eof=%d\n",
                dinfo.audioCodec, (unsigned)dinfo.audioRate,
                (unsigned)dinfo.audioChannels, (unsigned)audioFileSize,
                (unsigned)audioFifoBytes, (unsigned)audioSuppliedBytes,
                (unsigned)audioFeedIntervalMs, audioEof ? 1 : 0);
  return true;
}

static void loopAudio() {
  if (!audioOk || !audioOn || audioFailed || !audio || !audioFp) return;
  if (audioAttention) {

    int code = audioAttentionCode;
    audioAttention = false;
    if (audioEof) {

      err_t se = audio->stopPlayer(AudioClass::Player0);
      audioStopped = true;
      Serial.printf("audio attention code=%d eof: stopPlayer err=%d\n",
                    code, (int)se);
      return;
    }

    Serial.printf("audio attention code=%d: refill\n", code);
  }
  if (!audioStartMs) return;
  if (audioEof || audioStopped) return;

  for (int i = 0; i < 4; i++) {
    if (audioFifoLevel() + AUDIO_CHUNK_BYTES >
        audioFifoBytes - 2 * AUDIO_CHUNK_BYTES)
      break;
    if (!feedAudioChunk()) break;
    if (audioEof || audioFailed) break;
  }
  lastAudioMs = millis();
}
static bool setupAudio() {
  audioOk = false; audioStartMs = 0;
  if (!audioOn || !dinfo.audioPresent) {
    Serial.println("audio: none (video only)");
    api->freeAudioSamples(decoder);
    return false;
  }
  Serial.printf("audio codec=%d rate=%u ch=%u samples=%u extracting...\n",
                dinfo.audioCodec, (unsigned)dinfo.audioRate,
                (unsigned)dinfo.audioChannels,
                (unsigned)dinfo.audioSampleCount);
  lcd.drawColorBars();
  lcd.drawText("extracting...", 8, 220);

  if (dinfo.audioRate)
    audioDurMs = (uint32_t)((uint64_t)dinfo.audioSampleCount * 1152 *
                            1000 / dinfo.audioRate);
  if (dinfo.audioCodec == 1) {
    Serial.println("audio AAC: MP3/WAV only, reconvert (MP3 32kHz mono), video only");
    api->freeAudioSamples(decoder);
    return false;
  }
  bool extracted = extractAudio();
  api->freeAudioSamples(decoder);
  if (!extracted) { Serial.println("audio extract failed, video only"); return false; }
  if (audioFailed) { Serial.println("audio: disabled after failure, video only"); return false; }
  err_t e;
  if (!audio) {
    audio = AudioClass::getInstance();
    if (!audio) return audioFail("getInstance", -12);
    e = audio->begin(audioAttentionCb);
    if (e != AUDIOLIB_ECODE_OK) return audioFail("begin", e);
    e = audio->setRenderingClockMode(AS_CLKMODE_NORMAL);
    if (e != AUDIOLIB_ECODE_OK) return audioFail("setRenderingClockMode", e);

    e = audio->setPlayerMode(AS_SETPLAYER_OUTPUTDEVICE_SPHP,
                             AS_SP_DRV_MODE_LINEOUT,
                             AUDIO_FIFO_BYTES, AUDIO_CHUNK_BYTES);
    if (e != AUDIOLIB_ECODE_OK) {
      Serial.printf("audio setPlayerMode fifo=%u err=%d, fallback default\n",
                    (unsigned)AUDIO_FIFO_BYTES, (int)e);
      audioFifoBytes = 160 * 1024;
      e = audio->setPlayerMode(AS_SETPLAYER_OUTPUTDEVICE_SPHP,
                               AS_SP_DRV_MODE_LINEOUT);
    } else {
      audioFifoBytes = AUDIO_FIFO_BYTES;
    }
    Serial.printf("audio fifo player0=%u player1=%u\n",
                  (unsigned)audioFifoBytes, (unsigned)AUDIO_CHUNK_BYTES);
    if (e != AUDIOLIB_ECODE_OK) return audioFail("setPlayerMode", e);
  } else {

    e = audio->stopPlayer(AudioClass::Player0);
    if (e != AUDIOLIB_ECODE_OK)
      Serial.printf("audio stopPlayer err=%d (already stopped?)\n", (int)e);
  }
  uint8_t codec = dinfo.audioCodec == 3 ? AS_CODECTYPE_WAV
                                            : AS_CODECTYPE_MP3;

  e = audio->initPlayer(AudioClass::Player0, codec, "/mnt/spif/BIN",
                        dinfo.audioRate, AS_CHANNEL_MONO);
  Serial.printf("audio initPlayer dsp=/mnt/spif/BIN err=%d\n", (int)e);
  if (e != AUDIOLIB_ECODE_OK) {
    audio->stopPlayer(AudioClass::Player0);
    e = audio->initPlayer(AudioClass::Player0, codec, "/mnt/sd0/BIN",
                          dinfo.audioRate, AS_CHANNEL_MONO);
    Serial.printf("audio initPlayer dsp=/mnt/sd0/BIN err=%d\n", (int)e);
  }
  if (e != AUDIOLIB_ECODE_OK) return audioFail("initPlayer (BIN in spif or sd0)", e);
  audioOk = true;
  return true;
}

static const int MP4_LIST_MAX = 9;
static char mp4List[MP4_LIST_MAX][64];
static int presentCount = 0, defaultFile = 0;
static bool isSampleMp4(const char* name) {

  size_t n = strlen(name);
  if (n < 10) return false;
  const char* pre = "sample.";
  for (int i = 0; i < 7; i++) {
    char c = name[i];
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c != pre[i]) return false;
  }
  const char* suf = ".mp4";
  for (int i = 0; i < 4; i++) {
    char c = name[n - 4 + i];
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c != suf[i]) return false;
  }
  return n == 10 || n > 11;
}
static const char* baseName(const char* path) {
  const char* slash = strrchr(path, '/');
  return slash ? slash + 1 : path;
}
static void addMp4File(const char* rawName) {
  if (!rawName || !rawName[0]) return;
  const char* nm = baseName(rawName);
  if (!isSampleMp4(nm) || presentCount >= MP4_LIST_MAX) return;
  for (int i = 0; i < presentCount; i++)
    if (!strcmp(mp4List[i], nm)) return;
  snprintf(mp4List[presentCount], sizeof(mp4List[0]), "%s", nm);
  presentCount++;
}
static void collectMp4Files() {
  presentCount = 0; defaultFile = 0;
  Serial.println("ls /mnt/sd0 sample.*.mp4:");
  int seen = 0;
  DIR* dir = opendir("/mnt/sd0");
  if (dir) {
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
      if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, ".."))
        continue;
      seen++;
      Serial.printf(" ls entry=%s\n", ent->d_name);
      char full[96];
      snprintf(full, sizeof(full), "/mnt/sd0/%s", ent->d_name);
      struct stat st;
      if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) continue;
      addMp4File(ent->d_name);
    }
    closedir(dir);
  } else {
    Serial.printf(" ls: opendir /mnt/sd0 error=%d, fallback SD.open\n",
                  errno);
    File root = SD.open("/");
    if (!root) { Serial.println(" ls: SD root open error"); return; }
    while (true) {
      File entry = root.openNextFile();
      if (!entry) break;
      const char* nm = entry.name();
      seen++;
      Serial.printf(" ls entry=%s dir=%d\n", nm ? nm : "(null)",
                    entry.isDirectory() ? 1 : 0);
      if (!entry.isDirectory()) addMp4File(nm);
      entry.close();
    }
    root.close();
  }
  Serial.printf(" ls entries=%d matched=%d\n", seen, presentCount);

  for (int i = 0; i < presentCount; i++)
    for (int j = i + 1; j < presentCount; j++)
      if (strcmp(mp4List[j], mp4List[i]) < 0) {
        char tmp[64];
        snprintf(tmp, sizeof(tmp), "%s", mp4List[i]);
        snprintf(mp4List[i], sizeof(mp4List[0]), "%s", mp4List[j]);
        snprintf(mp4List[j], sizeof(mp4List[0]), "%s", tmp);
      }
  for (int i = 0; i < presentCount; i++) {
    Serial.printf(" file %d=%s\n", i + 1, mp4List[i]);
    if (!strcmp(mp4List[i], "sample.mp4")) defaultFile = i;
  }
  if (!presentCount) Serial.println(" file none (sample.*.mp4)");
}
static bool openSelectedFile() {
  decoderReady = false; haveFrame = false; playBaseMs = 0;

  if (audioFp) { fclose(audioFp); audioFp = nullptr; }
  if (audio) {
    audio->stopPlayer(AudioClass::Player0);
    err_t re = audio->setReadyMode();
    err_t ee = audio->end();
    Serial.printf("audio end ready=%d end=%d heap free=%u\n", (int)re,
                  (int)ee, (unsigned)mallinfo().fordblks);
    audio = nullptr;
  }
  audioOk = false; audioStopped = true; audioStartMs = 0;
  refStore.f.close(); refStore.opened = false;
  Serial.printf("heap free=%u (before open %s)\n",
                (unsigned)mallinfo().fordblks, mp4Path);
  reader.f.close(); reader.cur = ~0ULL;
  reader.f = SD.open(mp4Path);
  if (!reader.f) { Serial.printf("%s not found (SD root)\n", mp4Path); return false; }
  Serial.printf("%s %u bytes\n", mp4Path, (unsigned)reader.f.size());
  if (!api) { Serial.println("MP4DEC not loaded"); return false; }
  if (!decoder) decoder = api->create(nullptr);
  bool opened = decoder && api->open(decoder);
  refreshInfo();
  for (uint32_t i = 0; i < dinfo.boxCount; i++) {
    char bt[8]; uint64_t bp, bs;
    api->box(decoder, i, bt, &bp, &bs);
    Serial.printf("box %s pos=%u size=%u\n", bt, (unsigned)bp, (unsigned)bs);
  }
  if (!opened) {
    Serial.printf("decoder open error: %s\n", dinfo.error);
    return false;
  }
  Serial.printf("video %ux%u profile=%u codec=%s samples=%u/%u fps=%u.%02u\n",
                (unsigned)dinfo.width, (unsigned)dinfo.height,
                (unsigned)dinfo.profile, dinfo.codec,
                (unsigned)dinfo.sampleCount,
                (unsigned)dinfo.totalSampleCount,
                (unsigned)(dinfo.fps100 / 100),
                (unsigned)(dinfo.fps100 % 100));
  {
    int div = dinfo.width > 320 ? 2 : 1;
    int srcW = (int)dinfo.width / div, srcH = (int)dinfo.height / div;
    if (srcW > 320) srcW = 320;
    if (srcH > 240) srcH = 240;
    int outW = 0, outH = 0;
    fitLcdSize(srcW, srcH, outW, outH);
    Serial.printf("output %dx%d from %dx%d (ratio kept, lcd 320x240)\n",
                  outW, outH, srcW, srcH);
    char ob[32];
    snprintf(ob, sizeof(ob), "%dx%d", outW, outH);
    lcd.drawText(ob, 8, 220);
  }
  if (dinfo.spillNeeded && !refStore.openFile()) {
    Serial.println("linaRef.tmp open error");
    return false;
  }
  uint32_t heapFree = (uint32_t)mallinfo().fordblks;
  Serial.printf("heap free=%u need=%u\n", (unsigned)heapFree,
                (unsigned)dinfo.estimatedHeapBytes);
  if (heapFree < dinfo.estimatedHeapBytes) {

    Serial.printf("%ux%u muri: heap %u < need %u (Memory 1152KB audio)\n",
                  (unsigned)dinfo.width, (unsigned)dinfo.height,
                  (unsigned)heapFree, (unsigned)dinfo.estimatedHeapBytes);
    lcd.fillRect(0, 0, 320, 240, 0x0000);
    char mb[40];
    snprintf(mb, sizeof(mb), "%ux%u muri", (unsigned)dinfo.width,
             (unsigned)dinfo.height);
    lcd.drawText(mb, 8, 110);
    delay(800);
    if (presentCount > 0 &&
        strcmp(mp4Path, mp4List[defaultFile]) != 0) {
      snprintf(mp4Path, sizeof(mp4Path), "%s", mp4List[defaultFile]);
      Serial.printf("fallback file=%s (not stopping)\n", mp4Path);
      return openSelectedFile();
    }
    return false;
  }
  decoderReady = true;
  loopVideo();
  setupAudio();
  startAudio();
  return true;
}
static void pollSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n' || c < 0x20 || c > 0x7e) continue;
    Serial.printf("serial key=%c\n", c);
    if (c == 'a') {
      audioOn = !audioOn;
      if (!audioOn && audioOk && audio) audio->stopPlayer(AudioClass::Player0);
      if (audioOn) startAudio();
      Serial.printf("audio=%d\n", audioOn ? 1 : 0);
    } else if (c >= '1' && c <= '9') {
      collectMp4Files();
      if (c - '1' >= presentCount) {
        Serial.printf("file %c not in list (%d files)\n", c, presentCount);
      } else {
        snprintf(mp4Path, sizeof(mp4Path), "%s", mp4List[c - '1']);
        Serial.printf("file=%s\n", mp4Path);
        openSelectedFile();
      }
    } else {
      collectMp4Files();
    }
  }
}

static bool hostReadAt(void*, uint64_t pos, uint8_t* buf, uint32_t len) {
  return reader.readAt(pos, buf, len);
}
static uint64_t hostFileSize(void*) { return reader.fileSize(); }
static void hostRefSlot(void*, uint32_t n) { refStore.setSlotBytes(n); }
static bool hostRefWrite(void*, int slot, const uint8_t* d, size_t n) {
  return refStore.writePic(slot, d, n);
}
static bool hostRefRead(void*, int slot, size_t off, uint8_t* dst, size_t n) {
  return refStore.readWindow(slot, off, dst, n);
}
static const Mp4DecHost mp4Host = {
    malloc, free, memcpy, memset, memmove, memcmp, strlen, vsnprintf,
    hostReadAt, hostFileSize, hostRefSlot, hostRefWrite, hostRefRead};
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("spreMp4Player ver63 lcd+audio only lcd=spiDirect40MHz fast=hiddenPLT,nalDirect,bitInline rgb565BE fit320x240 fps=lcd+serial audio=MP3/WAV dsp=spif/sd0 fifo=61440 preload=fill feed=topup audioTmp=spif extract=colorbars sync=keyframe mem1152KB");
  Serial.println("decoder=BIN/MP4DEC (linaMp4Decoder self-made) on Spresense");
  if (!SD.begin()) { Serial.println("SD error"); return; }

  Serial.println("lcd begin (LovyanGFX direct, no sprite)...");
  if (!lcd.begin()) { Serial.println("lcd begin failed"); return; }
  lcd.drawColorBars();
  lcd.present();
  Serial.println("lcd color test done: red/green/blue/white");
  if (!mp4DecLoadAny(&mp4Host, &mp4dec)) {
    Serial.printf("MP4DEC load failed: %s\n", mp4dec.error);
    Serial.println("run mp4_dec_installer.ino, input 1 or 2, check Done/verify");
    return;
  }
  api = mp4dec.api;
  Serial.printf("MP4DEC loaded %s reloc=%u init=%u heap free=%u\n",
                mp4dec.path, (unsigned)mp4dec.relocCount,
                (unsigned)mp4dec.initCount,
                (unsigned)mallinfo().fordblks);
  collectMp4Files();
  if (presentCount > 0)
    snprintf(mp4Path, sizeof(mp4Path), "%s", mp4List[defaultFile]);
  Serial.printf("file=%s\n", mp4Path);
  if (!openSelectedFile()) return;
  Serial.printf("serial: 1-%d=file (ls above) a=audio\n", presentCount);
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
    int resOutW = 0, resOutH = 0;
    fitLcdSize(resSrcW, resSrcH, resOutW, resOutH);
    Serial.printf("lcd fps=%d.%d res=%ux%u=>%dx%d frame %u dec=%ums draw=%ums behind=%d skip=%u audioFeed=%u fifo=%u loop=%u heap=%u\n",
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
