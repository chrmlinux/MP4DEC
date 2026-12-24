#ifndef MP4PLAYER_HPP
#define MP4PLAYER_HPP
#pragma GCC optimize ("O3")
#include <SDHCI.h>
#include <Audio.h>
#include <malloc.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <pthread.h>
#include <time.h>
SDClass SD;
#include "mp4_dec_installer/mp4DecLoader.hpp"
#include "mp4_dec_installer/ili9341Loader.hpp"
#if defined(ARDUINO_ARCH_SPRESENSE)
#include <Arduino.h>
#include <SPI.h>
#include <nuttx/spi/spi.h>
#include <cxd56_spi.h>
#include <chip/hardware/cxd5602_memorymap.h>
#include <cxd56_dmac.h>
#endif
static inline void fitLcdSize(int srcW, int srcH, int& dstW, int& dstH,
                              int availH) {
  if (srcW <= 0 || srcH <= 0 || availH <= 0) {
    dstW = 0; dstH = 0; return;
  }
  if (320 * srcH <= availH * srcW) {
    dstW = 320; dstH = (srcH * 320 + srcW / 2) / srcW;
  } else {
    dstH = availH; dstW = (srcW * availH + srcH / 2) / srcH;
  }
  if (dstW < 1) dstW = 1; if (dstW > 320) dstW = 320;
  if (dstH < 1) dstH = 1; if (dstH > availH) dstH = availH;
}
static inline void lcdGeometry(int srcW, int srcH, int availH,
                               int& x, int& y, int& w, int& h) {
  if (srcW == 320 && srcH == 240) {
    x = 0; y = 0; w = 320; h = 240;
    return;
  }
  fitLcdSize(srcW, srcH, w, h, availH);
  x = (320 - w) / 2;
  y = 4 + (availH - h) / 2;
}
static inline void expandRowNearest(const uint16_t* src, uint16_t* dst,
                                    int dstW, const int16_t* xmap) {
  for (int dx = 0; dx < dstW; dx++) dst[dx] = src[xmap[dx]];
}
static inline void expandRow2x(const uint16_t* src, uint16_t* dst, int srcW) {
  for (int sx = 0; sx < srcW; sx++) {
    uint16_t v = src[sx]; dst[sx * 2] = v; dst[sx * 2 + 1] = v;
  }
}
static inline uint16_t swap16(uint16_t v) {
  return (uint16_t)((v >> 8) | (v << 8));
}
static inline void swapStripInPlace(uint16_t* buf, int n) {
  for (int i = 0; i < n; i++) buf[i] = swap16(buf[i]);
}
static Ili9341Loaded ili9341Loaded;
static const Ili9341Api* ili9341 = nullptr;
static uint32_t ili9341Millis() { return (uint32_t)millis(); }
static void ili9341Delay(uint32_t ms) { delay(ms); }
#if defined(ARDUINO_ARCH_SPRESENSE)
static struct spi_dev_s* ili9341SpiDev = nullptr;
static bool ili9341SpiTimeout = false;
static bool ili9341Bits16 = false;
static DMA_HANDLE ili9341DmaHandle = nullptr;
static DMA_HANDLE ili9341DmaRxHandle = nullptr;
static int ili9341DmaState = 0;
static bool ili9341DmaRunning = false;
static volatile bool ili9341DmaDone = true;
static volatile bool ili9341DmaRxDone = true;
static volatile bool ili9341DmaError = false;
static volatile uint32_t* ili9341Reg(uint32_t off) {
  return (volatile uint32_t*)(CXD56_IMG_SPI_BASE + off);
}
static volatile uint32_t* ili9341SpiSr() { return ili9341Reg(CXD56_SPI_SR_OFFSET); }
static volatile uint32_t* ili9341SpiDr() { return ili9341Reg(CXD56_SPI_DR_OFFSET); }
static volatile uint32_t* ili9341SpiCr0() {
  return ili9341Reg(CXD56_SPI_CR0_OFFSET);
}
static volatile uint32_t* ili9341SpiDmacr() {
  return ili9341Reg(CXD56_SPI_DMACR_OFFSET);
}
static void ili9341WaitWire() {
  if (ili9341SpiTimeout) return;
  volatile uint32_t* sr = ili9341SpiSr();
  uint32_t t0 = millis();
  while (!(*sr & SPI_SR_TFE) || (*sr & SPI_SR_BSY)) {
    if (millis() - t0 > 100) { ili9341SpiTimeout = true; return; }
  }
  while (*sr & SPI_SR_RNE) { volatile uint32_t d = *ili9341SpiDr(); (void)d; }
}
static void ili9341WaitTnf() {
  if (ili9341SpiTimeout) return;
  volatile uint32_t* sr = ili9341SpiSr();
  if (*sr & SPI_SR_TNF) return;
  uint32_t t0 = millis();
  while (!(*sr & SPI_SR_TNF)) {
    if (millis() - t0 > 100) { ili9341SpiTimeout = true; return; }
  }
}
static void ili9341Set16() {
  if (ili9341Bits16) return;
  ili9341WaitWire();
  *ili9341SpiCr0() |= 8u;
  ili9341Bits16 = true;
}
static void ili9341Set8() {
  if (!ili9341Bits16) return;
  ili9341WaitWire();
  *ili9341SpiCr0() &= ~8u;
  ili9341Bits16 = false;
}
static void ili9341GpioMode(int pin, int mode) { pinMode(pin, mode); }
static void ili9341GpioWrite(int pin, int value) { digitalWrite(pin, value); }
static bool ili9341SpiSetup() {
  SPI.begin();
  ili9341SpiDev = cxd56_spibus_initialize(4);
  return ili9341SpiDev != nullptr;
}
static void ili9341SpiLock() {
  ili9341SpiTimeout = false;
  SPI.beginTransaction(SPISettings(60 * 1000 * 1000, MSBFIRST, SPI_MODE0));
  if (ili9341SpiDev) ili9341SpiDev->ops->setbits(ili9341SpiDev, 8);
  ili9341Bits16 = false;
  *ili9341SpiDmacr() |= SPI_DMACR_TXDMAE | SPI_DMACR_RXDMAE;
}
static void ili9341SpiUnlock() {
  if (ili9341DmaRunning && ili9341DmaState > 0) {
    cxd56_dmastop(ili9341DmaHandle);
    cxd56_dmastop(ili9341DmaRxHandle);
  }
  ili9341DmaRunning = false;
  ili9341WaitWire();
  *ili9341SpiDmacr() &= ~(SPI_DMACR_TXDMAE | SPI_DMACR_RXDMAE);
  ili9341Set8();
  SPI.endTransaction();
}
static void ili9341SpiWriteBytes(const uint8_t* buf, uint32_t len) {
  ili9341Set8();
  volatile uint32_t* dr = ili9341SpiDr();
  for (uint32_t i = 0; i < len; i++) {
    ili9341WaitTnf();
    *dr = buf[i];
  }
  ili9341WaitWire();
}
static void ili9341SpiWriteWordsBE(const uint16_t* buf, uint32_t count) {
  ili9341Set16();
  volatile uint32_t* dr = ili9341SpiDr();
  for (uint32_t i = 0; i < count; i++) {
    ili9341WaitTnf();
    *dr = swap16(buf[i]);
  }
}
static bool ili9341DmaAvailable() {
  if (ili9341DmaState == 0) {
    ili9341DmaHandle = cxd56_dmachannel(2, 8192);
    ili9341DmaRxHandle = ili9341DmaHandle ? cxd56_dmachannel(3, 8192) : nullptr;
    ili9341DmaState = (ili9341DmaHandle && ili9341DmaRxHandle) ? 1 : -1;
  }
  return ili9341DmaState > 0;
}
static void ili9341DmaCallback(DMA_HANDLE, uint8_t status, void*) {
  if (status & CXD56_DMA_INTR_ERR) ili9341DmaError = true;
  ili9341DmaDone = true;
}
static void ili9341DmaRxCallback(DMA_HANDLE, uint8_t status, void*) {
  if (status & CXD56_DMA_INTR_ERR) ili9341DmaError = true;
  ili9341DmaRxDone = true;
}
static bool ili9341DmaPush(const uint16_t* buf, uint32_t count) {
  if (count > 0xfff || !ili9341DmaAvailable()) return false;
  ili9341Set16();
  ili9341DmaDone = false;
  ili9341DmaRxDone = false;
  ili9341DmaError = false;
  static const uintptr_t dr = (uintptr_t)((CXD56_IMG_SPI_BASE +
                              CXD56_SPI_DR_OFFSET) & 0x03ffffffu);
  static const dma_config_t txConf = {CXD56_DMA_PERIPHERAL_SPI4_TX,
      CXD56_DMAC_WIDTH16, CXD56_DMAC_WIDTH16};
  static const dma_config_t rxConf = {CXD56_DMA_PERIPHERAL_SPI4_RX,
      CXD56_DMAC_WIDTH16, CXD56_DMAC_WIDTH16};
  cxd56_txdmasetup(ili9341DmaHandle, dr, (uintptr_t)buf, (size_t)count, txConf);
  cxd56_rxdmasetup(ili9341DmaRxHandle, dr, (uintptr_t)0, (size_t)count, rxConf);
  __asm volatile("dsb" ::: "memory");
  cxd56_dmastart(ili9341DmaRxHandle, &ili9341DmaRxCallback, nullptr);
  cxd56_dmastart(ili9341DmaHandle, &ili9341DmaCallback, nullptr);
  ili9341DmaRunning = true;
  return true;
}
static bool ili9341DmaWait() {
  if (ili9341DmaState <= 0) return true;
  uint32_t t0 = millis();
  while (!ili9341DmaDone || !ili9341DmaRxDone) {
    if (millis() - t0 > 100) {
      cxd56_dmastop(ili9341DmaHandle);
      cxd56_dmastop(ili9341DmaRxHandle);
      *ili9341SpiDmacr() &= ~(SPI_DMACR_TXDMAE | SPI_DMACR_RXDMAE);
      ili9341DmaState = -1;
      ili9341DmaRunning = false;
      return false;
    }
  }
  return !ili9341DmaError;
}
#else
struct VmIli9341State {
  uint16_t gram[320 * 240] = {0};
  int gramFrames = 0;
  int barWriteCalls = 0;
  int barOnlyWriteCalls = 0;
  int fpsTextWriteCalls = 0;
  long barFillPx = 0;
  long barGreenErasedPx = 0;
};
static VmIli9341State vmIli9341;
static int vmIli9341Dc = 1;
static int vmIli9341Cmd = 0;
static uint8_t vmIli9341CmdData[4] = {0};
static int vmIli9341CmdDataLen = 0;
static int vmIli9341WinX = 0, vmIli9341WinY = 0, vmIli9341WinW = 320, vmIli9341WinH = 240;
static int vmIli9341AddrX = 0, vmIli9341AddrY = 0;
static uint32_t vmIli9341DmaWordsInLock = 0;
static bool vmIli9341WritePixel(uint16_t v) {
  bool bar = vmIli9341AddrY < 4;
  if (vmIli9341AddrX >= 0 && vmIli9341AddrX < 320 && vmIli9341AddrY >= 0 &&
      vmIli9341AddrY < 240) {
    uint16_t* p = &vmIli9341.gram[vmIli9341AddrY * 320 + vmIli9341AddrX];
    if (bar) {
      vmIli9341.barFillPx++;
      if (*p == 0x07E0 && v != 0x07E0) vmIli9341.barGreenErasedPx++;
    }
    *p = v;
  }
  vmIli9341AddrX++;
  if (vmIli9341AddrX >= vmIli9341WinX + vmIli9341WinW) {
    vmIli9341AddrX = vmIli9341WinX;
    vmIli9341AddrY++;
    if (vmIli9341AddrY >= vmIli9341WinY + vmIli9341WinH) vmIli9341AddrY = vmIli9341WinY;
  }
  return bar;
}
static void ili9341GpioMode(int, int) {}
static void ili9341GpioWrite(int pin, int value) {
  if (pin == 9) vmIli9341Dc = value;
}
static bool ili9341SpiSetup() { return true; }
static void ili9341SpiLock() { vmIli9341DmaWordsInLock = 0; }
static void ili9341SpiUnlock() {
  if (vmIli9341WinW >= 300 && vmIli9341WinH >= 100 &&
      vmIli9341DmaWordsInLock >=
          (uint32_t)(vmIli9341WinW * vmIli9341WinH / 2))
    vmIli9341.gramFrames++;
}
static void ili9341SpiWriteBytes(const uint8_t* buf, uint32_t len) {
  for (uint32_t i = 0; i < len; i++) {
    if (vmIli9341Dc == 0) {
      vmIli9341Cmd = buf[i];
      vmIli9341CmdDataLen = 0;
      if (vmIli9341Cmd == 0x2C) {
        vmIli9341AddrX = vmIli9341WinX;
        vmIli9341AddrY = vmIli9341WinY;
      }
    } else if ((vmIli9341Cmd == 0x2A || vmIli9341Cmd == 0x2B) &&
               vmIli9341CmdDataLen < 4) {
      vmIli9341CmdData[vmIli9341CmdDataLen++] = buf[i];
      if (vmIli9341CmdDataLen == 4) {
        int a = (vmIli9341CmdData[0] << 8) | vmIli9341CmdData[1];
        int b = (vmIli9341CmdData[2] << 8) | vmIli9341CmdData[3];
        if (vmIli9341Cmd == 0x2A) {
          vmIli9341WinX = a;
          vmIli9341WinW = b - a + 1;
        } else {
          vmIli9341WinY = a;
          vmIli9341WinH = b - a + 1;
        }
      }
    }
  }
}
static void ili9341SpiWriteWordsBE(const uint16_t* buf, uint32_t count) {
  if (vmIli9341WinY == 0 && vmIli9341WinH == 4)
    vmIli9341.barOnlyWriteCalls++;
  if (vmIli9341WinY == 230 && vmIli9341WinH == 10)
    vmIli9341.fpsTextWriteCalls++;
  bool bar = false;
  for (uint32_t i = 0; i < count; i++)
    if (vmIli9341WritePixel(swap16(buf[i]))) bar = true;
  if (bar) vmIli9341.barWriteCalls++;
}
static bool ili9341DmaAvailable() { return true; }
static bool ili9341DmaPush(const uint16_t* buf, uint32_t count) {
  if (count > 0xfff) return false;
  bool bar = false;
  for (uint32_t i = 0; i < count; i++)
    if (vmIli9341WritePixel(buf[i])) bar = true;
  if (bar) vmIli9341.barWriteCalls++;
  vmIli9341DmaWordsInLock += count;
  return true;
}
static bool ili9341DmaWait() { return true; }
#endif
static const Ili9341Host ili9341Host = {
    malloc, free, memcpy, memset, memmove, memcmp, strlen, vsnprintf,
    ili9341Millis, ili9341Delay, ili9341GpioMode, ili9341GpioWrite, ili9341SpiSetup,
    ili9341SpiLock, ili9341SpiUnlock, ili9341SpiWriteBytes, ili9341SpiWriteWordsBE,
    ili9341DmaAvailable, ili9341DmaPush, ili9341DmaWait};
static bool debugOn = false;
static int videoAvailH() { return 240 - 4; }
#define DBG(...) do { if (debugOn) Serial.printf(__VA_ARGS__); } while (0)
#define DBGLN(x) do { if (debugOn) Serial.println(x); } while (0)

static char mp4Path[64] = "sample.mp4";

struct SdReader {
  File f;
  uint64_t cur = ~0ULL;
  uint8_t* cache = nullptr;
  uint32_t cacheCap = 0;
  uint64_t cachePos = 0;
  uint32_t cacheLen = 0;
  uint32_t seekCount = 0, readCount = 0;
  uint64_t readBytes = 0;
  uint64_t sizeCache = 0;
  bool sizeKnown = false;
  void resetCounters() { seekCount = 0; readCount = 0; readBytes = 0; }
  bool enableCache() {
    if (cache) return true;
    const uint32_t sizes[3] = {32768, 16384, 8192};
    for (int i = 0; i < 3; i++) {
      if (mallinfo().fordblks < (int)sizes[i] + 96 * 1024) continue;
      cache = (uint8_t*)malloc(sizes[i]);
      if (cache) { cacheCap = sizes[i]; cacheLen = 0; return true; }
    }
    return false;
  }
  void disableCache() {
    free(cache); cache = nullptr; cacheCap = 0; cacheLen = 0;
  }
  bool readRaw(uint64_t pos, uint8_t* buf, uint32_t len) {
    if (cur != pos) {
      if (!f.seek((uint32_t)pos)) { cur = ~0ULL; return false; }
      seekCount++;
      cur = pos;
    }
    uint32_t done = 0;
    while (done < len) {
      uint32_t n = len - done;
      if (n > 8192) n = 8192;
      int got = f.read(buf + done, n);
      readCount++;
      if (got <= 0) { cur = ~0ULL; return false; }
      done += (uint32_t)got;
      cur += (uint64_t)got;
      readBytes += (uint64_t)got;
    }
    return true;
  }
  bool readAt(uint64_t pos, uint8_t* buf, uint32_t len) {
    if (cache && len <= cacheCap) {
      if (cacheLen && pos >= cachePos &&
          pos + len <= cachePos + cacheLen) {
        memcpy(buf, cache + (pos - cachePos), len);
        return true;
      }
      uint64_t sz = fileSize();
      if (pos + len > sz) return false;
      uint32_t want = cacheCap;
      if (pos + want > sz) want = (uint32_t)(sz - pos);
      if (!readRaw(pos, cache, want)) { cacheLen = 0; return false; }
      cachePos = pos;
      cacheLen = want;
      memcpy(buf, cache, len);
      return true;
    }
    return readRaw(pos, buf, len);
  }
  uint64_t fileSize() { return sizeKnown ? sizeCache : f.size(); }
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
static bool decoderReady = false;
static bool haveFrame = false;
static uint16_t stripBuf[2][320 * 12];
static uint16_t srcStripBuf[320 * 12];
static int fps10 = 0;
static uint32_t dispCount = 0, dispStartMs = 0;
static int avgFps10 = 0;
static uint32_t fpsWindowStart = 0, fpsWindowCount = 0;
static bool fpsUpdated = false;
static AudioClass* audio = nullptr;
static FILE* audioFp = nullptr;
static bool audioOk = false, audioFailed = false, audioOn = true;
static int audioInitedCodec = -1;
static uint32_t audioInitedRate = 0;
static uint32_t audioInitedCh = 0;
static bool audioPlaying = false;

static char audioCacheFlash[64] = "/mnt/spif/spreMp4Audio.tmp";
static char audioCacheSd[64] = "/mnt/sd0/spreMp4Audio.tmp";
static const char* audioTmpPath = audioCacheFlash;
static uint32_t audioExtractBytes = 0, audioExtractMs = 0;
static bool audioCacheReady = false, audioCacheHit = false;
static uint32_t audioCacheBytes = 0;
static uint32_t playBaseMs = 0, playBaseFrame = 0;
static uint32_t nextDisplayMs = 0;
static int displayStride = 1;
static uint32_t emaDecMs = 0, emaDrawMs = 0;
static volatile bool audioAttention = false;
static volatile int audioAttentionCode = 0;
static volatile int audioAttentionSub = 0;
static uint32_t lastAudioMs = 0, audioFeedCount = 0;
static bool audioEof = false, audioStopped = false;
static uint32_t audioFeedIntervalMs = 768, audioFileSize = 0;

static const uint32_t AUDIO_FIFO_BYTES = 10 * 6144;
static const uint32_t AUDIO_CHUNK_BYTES = 6144;
static uint32_t audioFifoBytes = AUDIO_FIFO_BYTES;
static uint32_t audioBytesPerSec = 8000;
static uint32_t audioSuppliedBytes = 0, audioStartMs = 0;
static uint32_t audioResumeMs = 0;
static uint32_t audioDurMs = 0, syncSkipCount = 0;

static uint8_t audioPend[6144];
static uint32_t audioPendLen = 0;
static uint32_t audioReadPos = 0;
static uint32_t audioAcceptedPos = 0;
static uint32_t audioLastFeedMs = 0, audioLastFeedTryMs = 0;
static uint32_t audioFullSinceMs = 0, audioNextRecoverMs = 0;
static uint32_t audioRecoverCount = 0, audioReadErrCount = 0;
static bool audioRecoverPending = false;
static int lastBarW = -1;
static bool fpsOverlayShown = false;
static int32_t lastBehind = 0;
static uint32_t prevFrameIndex = 0, lastBeatMs = 0;
static char pendingKey = 0;
static bool switchAborted = false;
static bool switchBarActive = false;
static bool progressDialogActive = false;
static uint32_t progressDialogStartMs = 0;
static int extractProgressBase = 0, extractProgressRange = 100;
static char extractTitle[29] = "extracting...";
static int extractPercentShown = -1;
static int extractSerialPercent = -1;
static const char* extractPhase = "cache check";
static uint8_t audioSampleBuf[8192];
static char tmpQueue[24][96];
static uint32_t tmpQueueBytes[24];
static int tmpQueueCount = 0;
static char tmpDeleting[96] = {0};
static char tmpProtected[96] = {0};
static pthread_t tmpThread;
static pthread_mutex_t tmpMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t tmpCond = PTHREAD_COND_INITIALIZER;
static bool tmpThreadOk = false, tmpThreadTried = false;
static uint32_t stageCacheMs = 0, stageExtractMs = 0, stageScanMs = 0;
static uint32_t stageInitMs = 0, stagePreallocMs = 0, stagePreloadMs = 0;
static uint32_t lastDecMs = 0, lastDrawMs = 0, loopCount = 0;
static void audioAttentionCb(const ErrorAttentionParam* p) {
  audioAttentionCode = p ? (int)p->error_code : 0;
  audioAttentionSub = p ? (int)p->error_att_sub_code : 0;
  audioAttention = true;
}

static bool checkSerialInterrupt() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == 'd') {
      debugOn = !debugOn;
      Serial.printf("debug=%d\n", debugOn ? 1 : 0);
    } else if ((c >= '1' && c <= '9') || c == 'a') {
      pendingKey = c;
    }
  }
  return pendingKey >= '1' && pendingKey <= '9';
}

static void stopAudioNow() {
  if (!audio || !audioPlaying) return;
  audio->setVolume(-1020);
  err_t e = audio->stopPlayer(AudioClass::Player0, AS_STOPPLAYER_NORMAL);
  audioPlaying = false;
  audioStopped = true;
  if (e != AUDIOLIB_ECODE_OK) {

    audioInitedCodec = -1; audioInitedRate = 0; audioInitedCh = 0;
  }
}
static bool audioFail(const char* where, err_t e) {
  DBG("audio %s error=%d, video only (Memory 1152KB for audio)\n",
                where, (int)e);
  audioOk = false; audioFailed = true;
  stopAudioNow();
  if (audioFp) { fclose(audioFp); audioFp = nullptr; }
  return false;
}
static void noteDisplayed() {
  uint32_t now = millis();
  if (!dispStartMs) dispStartMs = now;
  dispCount++;
  if (!fpsWindowStart) fpsWindowStart = now;
  fpsWindowCount++;
  uint32_t el = now - fpsWindowStart;
  if (el >= 200)
    fps10 = (int)(fpsWindowCount * 10000 / el);
  if (el >= 1000) {
    fpsWindowStart = now; fpsWindowCount = 0; fpsUpdated = true;
  }
}

static uint16_t* backBuf = nullptr;
static int backBufCap = 0;
static pthread_t drawThread;
static pthread_mutex_t drawMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t drawCond = PTHREAD_COND_INITIALIZER;
static int drawState = 0;
static bool drawThreadOk = false, drawThreadTried = false;
static int jobX = 0, jobY = 0, jobW = 0, jobH = 0;
static int jobLabelW = 0, jobLabelH = 0;
static int jobSrcW = 0, jobSrcH = 0;
static int jobBarW = 0;
static bool jobOverlayComposited = false;
static bool jobBarForce = false;
static int lastGeomX = -1, lastGeomY = -1, lastGeomW = -1, lastGeomH = -1;

static void drawPlayBar(int barW, bool force) {
  if (barW < 0) barW = 0;
  if (barW > 320) barW = 320;
  if (!force && barW == lastBarW) return;
  if (force || lastBarW < 0) {
    if (barW > 0) ili9341->fillRect(0, 0, barW, 4, 0x07E0);
    if (barW < 320) ili9341->fillRect(barW, 0, 320 - barW, 4, 0x2104);
  } else if (barW > lastBarW) {
    ili9341->fillRect(lastBarW, 0, barW - lastBarW, 4, 0x07E0);
  } else {
    ili9341->fillRect(barW, 0, lastBarW - barW, 4, 0x2104);
  }
  lastBarW = barW;
}
static int playBarWidth() {
  if (!dinfo.sampleCount) return 0;
  uint64_t w = (uint64_t)dinfo.frameIndex * 320 / dinfo.sampleCount;
  return w > 320 ? 320 : (int)w;
}
static int lastFpsDrawn10 = -1, lastFpsSrcW = -1, lastFpsSrcH = -1;
static int lastFpsOutW = -1, lastFpsOutH = -1;
static bool fpsDrawnValid = false;
static void maybeDrawFps(int srcW, int srcH, int outW, int outH, bool force) {
  if (!debugOn) return;
  if (!force && fpsDrawnValid && fpsOverlayShown && fps10 == lastFpsDrawn10 &&
      srcW == lastFpsSrcW && srcH == lastFpsSrcH && outW == lastFpsOutW &&
      outH == lastFpsOutH)
    return;
  ili9341->drawFps(fps10, srcW, srcH, outW, outH);
  lastFpsDrawn10 = fps10;
  lastFpsSrcW = srcW; lastFpsSrcH = srcH;
  lastFpsOutW = outW; lastFpsOutH = outH;
  fpsDrawnValid = true;
  fpsOverlayShown = true;
}
static const uint8_t* overlayGlyph(char c) {
  switch (c) {
  case '.': { static const uint8_t r[5]={0,0,0,0,2}; return r; }
  case '0': { static const uint8_t r[5]={7,5,5,5,7}; return r; }
  case '1': { static const uint8_t r[5]={2,6,2,2,7}; return r; }
  case '2': { static const uint8_t r[5]={7,1,7,4,7}; return r; }
  case '3': { static const uint8_t r[5]={7,1,3,1,7}; return r; }
  case '4': { static const uint8_t r[5]={5,5,7,1,1}; return r; }
  case '5': { static const uint8_t r[5]={7,4,7,1,7}; return r; }
  case '6': { static const uint8_t r[5]={7,4,7,5,7}; return r; }
  case '7': { static const uint8_t r[5]={7,1,2,2,2}; return r; }
  case '8': { static const uint8_t r[5]={7,5,7,5,7}; return r; }
  case '9': { static const uint8_t r[5]={7,5,7,1,7}; return r; }
  case 'x': { static const uint8_t r[5]={5,5,2,5,5}; return r; }
  case 'f': { static const uint8_t r[5]={3,4,7,4,4}; return r; }
  case 'p': { static const uint8_t r[5]={6,5,6,4,4}; return r; }
  case 's': { static const uint8_t r[5]={3,4,2,1,6}; return r; }
  case '=': { static const uint8_t r[5]={0,7,0,7,0}; return r; }
  case '>': { static const uint8_t r[5]={4,2,1,2,4}; return r; }
  case '(': { static const uint8_t r[5]={1,2,2,2,1}; return r; }
  case ')': { static const uint8_t r[5]={4,2,2,2,4}; return r; }
  case '[': { static const uint8_t r[5]={3,2,2,2,3}; return r; }
  case ']': { static const uint8_t r[5]={6,2,2,2,6}; return r; }
  case '|': { static const uint8_t r[5]={2,2,2,2,2}; return r; }
  case '/': { static const uint8_t r[5]={1,1,2,4,4}; return r; }
  case '-': { static const uint8_t r[5]={0,0,7,0,0}; return r; }
  case '\\': { static const uint8_t r[5]={4,4,2,1,1}; return r; }
  default: { static const uint8_t r[5] = {0,0,0,0,0}; return r; }
  }
}
static int overlaySpinIndex = 0;
static void compositeOverlayStrip(uint16_t* buf, int stripX, int stripY,
                                  int stripW, int rows, int outW, int outH,
                                  bool littleEndian) {
  auto put = [&](int x, int y, uint16_t color) {
    if (x < stripX || x >= stripX + stripW || y < stripY ||
        y >= stripY + rows) return;
    buf[(y - stripY) * stripW + (x - stripX)] =
        littleEndian ? color : swap16(color);
  };
  if (stripY < 4) {
    int barW = playBarWidth();
    for (int y = 0; y < 4; y++)
      for (int x = 0; x < 320; x++)
        put(x, y, x < barW ? 0x07E0 : 0x2104);
    lastBarW = barW;
  }
  if (!debugOn || stripY + rows <= 230) return;
  static const char spinChars[4] = {'|', '/', '-', '\\'};
  char text[48];
  int n = snprintf(text, sizeof(text), "[%c] %2d.%d fps (%dx%d => %dx%d)",
                   spinChars[overlaySpinIndex & 3], fps10 / 10, fps10 % 10,
                   (int)dinfo.width, (int)dinfo.height, outW, outH);
  if (stripY <= 230 && 230 < stripY + rows) overlaySpinIndex++;
  if (n < 0) n = 0;
  if (n > 36) n = 36;
  for (int i = n; i < 36; i++) text[i] = ' ';
  text[36] = '\0';
  for (int r = 0; r < 5; r++) {
    for (int ci = 0; ci < 36; ci++) {
      const uint8_t* g = overlayGlyph(text[ci]);
      for (int c = 0; c < 3; c++) {
        uint16_t color = (g[r] & (4 >> c)) ? 0xFFFF : 0x0000;
        int x = 2 + ci * 8 + c * 2;
        put(x, 230 + r * 2, color);
        put(x + 1, 230 + r * 2, color);
        put(x, 231 + r * 2, color);
        put(x + 1, 231 + r * 2, color);
      }
      if (ci + 1 < 36) {
        int x = 2 + ci * 8 + 6;
        put(x, 230 + r * 2, 0x0000);
        put(x + 1, 230 + r * 2, 0x0000);
        put(x, 231 + r * 2, 0x0000);
        put(x + 1, 231 + r * 2, 0x0000);
      }
    }
  }
  fpsOverlayShown = true;
  fpsDrawnValid = false;
}
static void* drawWorker(void*) {
  for (;;) {
    pthread_mutex_lock(&drawMutex);
    while (drawState != 1) pthread_cond_wait(&drawCond, &drawMutex);
    int x = jobX, y = jobY, w = jobW, h = jobH;
    int labelW = jobLabelW, labelH = jobLabelH;
    int srcW = jobSrcW, srcH = jobSrcH;
    int barW = jobBarW; bool barForce = jobBarForce;
    bool overlayComposited = jobOverlayComposited;
    pthread_mutex_unlock(&drawMutex);
    {
      ili9341->beginFrame(x, y, w, h);
      bool useDma = ili9341->dmaAvailable();
      bool busy = false;
      for (int yy = 0; yy < h; yy += 12) {
        int rows = h - yy < 12 ? h - yy : 12;
        if (useDma) {
          if (busy && !ili9341->waitDma()) useDma = false;
          else if (ili9341->pushStripDmaAsync(w, rows, backBuf + yy * w)) {
            busy = true; continue;
          } else useDma = false;
        }
        swapStripInPlace(backBuf + yy * w, w * rows);
        ili9341->pushStripRowsBE(w, rows, backBuf + yy * w);
      }
      if (busy) ili9341->waitDma();
      ili9341->endFrame();
    }
    if (!overlayComposited) {
      maybeDrawFps(srcW, srcH, labelW, labelH, barForce);
      drawPlayBar(barW, barForce);
    }
    pthread_mutex_lock(&drawMutex);
    drawState = 2;
    pthread_cond_broadcast(&drawCond);
    pthread_mutex_unlock(&drawMutex);
  }
  return nullptr;
}
static void waitDrawIdle();
static bool ensureDrawThread(int pixels) {
  if (!backBuf || backBufCap < pixels) {
    waitDrawIdle();

    if (mallinfo().fordblks < (size_t)pixels * 2 + 96 * 1024) return false;
    free(backBuf); backBuf = nullptr; backBufCap = 0;
    uint16_t* p = (uint16_t*)malloc((size_t)pixels * sizeof(uint16_t));
    if (!p) return false;
    backBuf = p; backBufCap = pixels;
  }
  if (!drawThreadTried) {
    drawThreadTried = true;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8192);
    drawThreadOk = pthread_create(&drawThread, &attr, drawWorker, nullptr) == 0;
    pthread_attr_destroy(&attr);
    if (drawThreadOk) drawState = 2;
    DBG("draw thread %s backBuf=%d\n", drawThreadOk ? "ok" : "failed", pixels);
  }
  return drawThreadOk;
}
static void waitDrawIdle() {
  if (!drawThreadOk) return;
  pthread_mutex_lock(&drawMutex);
  uint32_t t0 = millis();
  while (drawState == 1) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_nsec += 100 * 1000 * 1000;
    if (ts.tv_nsec >= 1000 * 1000 * 1000) {
      ts.tv_sec++;
      ts.tv_nsec -= 1000 * 1000 * 1000;
    }
    pthread_cond_timedwait(&drawCond, &drawMutex, &ts);
    if (drawState == 1 && millis() - t0 > 500) {
      Serial.printf("draw thread wait timeout state=%d\n", drawState);
      break;
    }
  }
  pthread_mutex_unlock(&drawMutex);
}
static void startDrawJob(int x, int y, int w, int h,
                         int labelW, int labelH, bool barForce,
                         bool overlayComposited = false) {
  pthread_mutex_lock(&drawMutex);
  jobX = x; jobY = y; jobW = w; jobH = h;
  jobLabelW = labelW; jobLabelH = labelH;
  jobSrcW = (int)dinfo.width; jobSrcH = (int)dinfo.height;
  jobBarW = playBarWidth();
  jobBarForce = barForce;
  jobOverlayComposited = overlayComposited;
  drawState = 1;
  pthread_cond_signal(&drawCond);
  pthread_mutex_unlock(&drawMutex);
}
static void drawCurrentLcd() {
  if (!haveFrame) return;
  int div = dinfo.width > 320 ? 2 : 1;
  int srcW = (int)dinfo.width / div;
  int srcH = (int)dinfo.height / div;
  if (srcW > 320) srcW = 320;
  if (srcH > 240) srcH = 240;

  int w = 0, h = 0, x = 0, y = 0;
  lcdGeometry(srcW, srcH, videoAvailH(), x, y, w, h);
  bool fullScreen = x == 0 && y == 0 && w == 320 && h == 240;
  if (!debugOn && fpsOverlayShown) {
    if (!fullScreen) {
      waitDrawIdle();
      ili9341->fillRect(0, 230, 320, 10, 0x0000);
    }
    fpsOverlayShown = false;
    fpsDrawnValid = false;
  }

  int drawH = h;
  bool geomChanged = x != lastGeomX || y != lastGeomY ||
                     w != lastGeomW || drawH != lastGeomH;
  lastGeomX = x; lastGeomY = y; lastGeomW = w; lastGeomH = drawH;

  if (w == srcW && h == srcH && !(w == 320 && h == 240) &&
      ensureDrawThread(w * drawH)) {

    waitDrawIdle();
    bool overlayComposited = y < 4 || y + drawH > 230;
    for (int yy = 0; yy < drawH; yy += 12) {
      int rows = drawH - yy < 12 ? drawH - yy : 12;
      api->convertScaledRows(decoder, yy, rows, w, div, backBuf + yy * w);
      if (overlayComposited)
        compositeOverlayStrip(backBuf + yy * w, x, y + yy, w, rows, w, h,
                              true);
    }
    startDrawJob(x, y, w, drawH, w, h, geomChanged || y == 0,
                 overlayComposited);
    return;
  }
  waitDrawIdle();
  ili9341->beginFrame(x, y, w, drawH);

  bool useDma = ili9341->dmaAvailable();
  static bool dmaReported = false;
  if (!dmaReported) {
    dmaReported = true;
    DBGLN(useDma ? "lcd dma ch2/ch3 allocated" : "lcd dma unavailable, polling");
  }
  int cur = 0;
  bool dmaBusy = false;

  auto convertRows = [&](int y0, int rows, int outW, uint16_t* out) {
    if (useDma)
      api->convertScaledRows(decoder, y0, rows, outW, div, out);
    else
      api->convertScaledRowsBE(decoder, y0, rows, outW, div, out);
  };
  auto pushStrip = [&](int rows) {
    bool le = useDma;
    if (useDma) {
      if (dmaBusy && !ili9341->waitDma()) {
        useDma = false;
        DBGLN("lcd dma timeout, polling fallback");
      } else if (ili9341->pushStripDmaAsync(w, rows, stripBuf[cur])) {
        dmaBusy = true;
        cur ^= 1;
        return;
      } else {
        useDma = false;
      }
    }
    if (le) swapStripInPlace(stripBuf[cur], w * rows);
    ili9341->pushStripRowsBE(w, rows, stripBuf[cur]);
  };
  if (w == srcW && h == srcH) {
    for (int yy = 0; yy < drawH; yy += 12) {
      int rows = drawH - yy < 12 ? drawH - yy : 12;
      convertRows(yy, rows, w, stripBuf[cur]);
      if (fullScreen || y < 4 || y + drawH > 230)
        compositeOverlayStrip(stripBuf[cur], x, y + yy, w, rows, w, h,
                              useDma);
      pushStrip(rows);
    }
  } else {
    static int16_t xmap[320];
    for (int dx = 0; dx < w; dx++) xmap[dx] = (int16_t)(dx * srcW / w);
    for (int yy = 0; yy < drawH;) {
      int rows = drawH - yy < 12 ? drawH - yy : 12;
      int sy0 = yy * srcH / h;
      int sy1 = (yy + rows - 1) * srcH / h + 1;
      while (rows > 1 && sy1 - sy0 > 12) {
        rows--;
        sy1 = (yy + rows - 1) * srcH / h + 1;
      }
      convertRows(sy0, sy1 - sy0, srcW, srcStripBuf);
      int prevSy = -1;
      for (int r = 0; r < rows; r++) {
        int sy = (yy + r) * srcH / h;
        uint16_t* dst = stripBuf[cur] + r * w;
        if (sy == prevSy) {
          memcpy(dst, dst - w, (size_t)w * sizeof(uint16_t));
        } else {
          if (w == srcW * 2)
            expandRow2x(srcStripBuf + (sy - sy0) * srcW, dst, srcW);
          else
            expandRowNearest(srcStripBuf + (sy - sy0) * srcW, dst,
                                    w, xmap);
          prevSy = sy;
        }
      }
      if (y < 4 || y + drawH > 230)
        compositeOverlayStrip(stripBuf[cur], x, y + yy, w, rows, w, h,
                              useDma);
      pushStrip(rows);
      yy += rows;
    }
  }
  if (dmaBusy && !ili9341->waitDma())
    DBGLN("lcd dma timeout, polling fallback");
  ili9341->endFrame();
  if (!fullScreen && !(y < 4 || y + drawH > 230)) {
    maybeDrawFps((int)dinfo.width, (int)dinfo.height, w, h, geomChanged);
    drawPlayBar(playBarWidth(), geomChanged);
  }
}
static bool startAudio();
static void loopAudio();

static void beginSwitchBar(const char* title) {
  waitDrawIdle();
  stopAudioNow();
  lastBarW = -1;
  fpsDrawnValid = false;
  snprintf(extractTitle, sizeof(extractTitle), "%s", title);
  ili9341->drawColorBars();
  extractProgressBase = 0; extractProgressRange = 100;
  progressDialogActive = true;
  switchBarActive = true;
  progressDialogStartMs = millis();
  extractPercentShown = 0;
  ili9341->drawProgressDialog(extractTitle, 0);
}

static void loopVideo() {
  if (!decoderReady) return;
  if (Serial.available()) return;
  uint32_t now = millis();
  if (!playBaseMs) { playBaseMs = now; playBaseFrame = dinfo.frameIndex; }
  uint32_t fps100 = dinfo.fps100 ? dinfo.fps100 : 1500;
  uint32_t intervalMs = 100000 / fps100;
  if (!intervalMs) intervalMs = 66;
  if (nextDisplayMs && (int32_t)(now - nextDisplayMs) < 0 && haveFrame)
    return;
  if (audioOk && audioOn && audioPlaying && audioStartMs && haveFrame) {
    uint32_t audioMs = audioResumeMs + (now - audioStartMs);
    uint32_t videoMs = (uint32_t)((uint64_t)dinfo.frameIndex * 100000 /
                                  fps100);
    if (videoMs > audioMs + intervalMs) return;
  }
  uint32_t target = playBaseFrame +
      (uint32_t)((uint64_t)(now - playBaseMs) * fps100 / 100000);
  lastBehind = (int32_t)target - (int32_t)dinfo.frameIndex;
  uint32_t t0 = millis();
  int decoded = 0;
  bool wrapped = false;
  while (decoded < displayStride) {
    int hw = 0, hh = 0;
    uint32_t beforeIdx = dinfo.frameIndex;
    bool decOk = api->decodeNext(decoder, &hw, &hh);
    refreshInfo();
    if (dinfo.frameIndex < beforeIdx) wrapped = true;
    if (!decOk) {
      Serial.printf("decode error: %s\n", dinfo.error);
      if (strstr(dinfo.error, "out of memory")) {
        decoderReady = false; haveFrame = false;
        Serial.println("stopped: press 1-9 to open another file");
      }
      playBaseMs = millis(); playBaseFrame = dinfo.frameIndex;
      return;
    }
    haveFrame = true; decoded++;
    loopAudio();
    if (dinfo.decodedCount == 1)
      DBG("first frame decoded %ux%u\n",
                    (unsigned)dinfo.width, (unsigned)dinfo.height);
  }

  if (!audioOk || !audioOn) {
    if (dinfo.frameIndex <= target) {
      playBaseMs = millis(); playBaseFrame = dinfo.frameIndex;
    }
  }
  lastDecMs = millis() - t0;
  if (Serial.available()) return;
  t0 = millis();
  if (!switchBarActive) {
    drawCurrentLcd();
    noteDisplayed();
  }
  lastDrawMs = millis() - t0;
  {
    uint32_t decPer = decoded ? lastDecMs / (uint32_t)decoded : lastDecMs;
    emaDecMs = emaDecMs ? (emaDecMs * 3 + decPer) / 4 : decPer;
    emaDrawMs = emaDrawMs ? (emaDrawMs * 3 + lastDrawMs) / 4 : lastDrawMs;
    int want = displayStride;
    if (emaDecMs + emaDrawMs > intervalMs) want = 2;
    else if (emaDecMs + emaDrawMs < intervalMs * 4 / 5) want = 1;
    if (want != displayStride) {
      Serial.printf("display stride %d->%d dec=%ums draw=%ums interval=%ums\n",
                    displayStride, want, (unsigned)emaDecMs,
                    (unsigned)emaDrawMs, (unsigned)intervalMs);
      displayStride = want;
    }
    uint32_t due = nextDisplayMs ? nextDisplayMs : now;
    nextDisplayMs = due + intervalMs * (uint32_t)displayStride;
    uint32_t after = millis();
    if ((int32_t)(after - nextDisplayMs) > (int32_t)intervalMs)
      nextDisplayMs = after;
  }
  if (dinfo.decodedCount <= 1)
    DBG("first frame drawn dec=%ums draw=%ums\n",
                  (unsigned)lastDecMs, (unsigned)lastDrawMs);
  if (wrapped && audioOk && audioOn && !audioFailed) {

    DBGLN("video loop: restart audio");

    if (audio && !audioStopped) stopAudioNow();
    audioStopped = false;
    audioAttention = false;
    startAudio();
  }
  prevFrameIndex = dinfo.frameIndex;
  if (wrapped && dispCount > 1 && dispStartMs) {
    uint32_t el = millis() - dispStartMs;
    if (el > 0) {
      avgFps10 = (int)(dispCount * 10000 / el);
      Serial.printf("avg fps=%d.%d frames=%u\n", avgFps10 / 10,
                    avgFps10 % 10, (unsigned)dispCount);
      char ab[48];
      snprintf(ab, sizeof(ab), "avg %2d.%d fps                        ",
                   avgFps10 / 10, avgFps10 % 10);
      waitDrawIdle();
      ili9341->drawText(ab, 2, 230);
    }
    dispCount = 0; dispStartMs = 0;
  }
}

static void showExtractProgress(uint32_t done, uint32_t total) {
  if (!total) return;
  int percent = extractProgressBase +
      (int)((uint64_t)done * extractProgressRange / total);
  if (percent > 100) percent = 100;
  if (percent / 10 != extractSerialPercent / 10) {
    extractSerialPercent = percent;
    Serial.printf("audio %s %d%%\n", extractPhase, percent);
  }
  if (!progressDialogActive) return;
  if (percent == extractPercentShown) return;
  extractPercentShown = percent;
  ili9341->drawProgressDialog(extractTitle, percent);
}
static bool extractAudioTo(const char* path, uint32_t* outBytes) {
  uint32_t unlinkT0 = millis();
  struct stat ust;
  uint32_t oldBytes = stat(path, &ust) == 0 ? (uint32_t)ust.st_size : 0;
  unlink(path);
  if (oldBytes)
    Serial.printf("audio extract unlink old %s bytes=%u ms=%u\n", path,
                  (unsigned)oldBytes, (unsigned)(millis() - unlinkT0));
  FILE* out = fopen(path, "wb");
  if (!out) {
    DBG("audio extract fopen %s errno=%d\n", path, errno);
    return false;
  }
  uint8_t* buf = audioSampleBuf;
  uint8_t* agg = (uint8_t*)malloc(32768);
  const uint32_t aggCap = agg ? 32768 : 0;
  uint32_t aggLen = 0;
  auto flushAgg = [&]() -> bool {
    if (!aggLen) return true;
    bool ok = fwrite(agg, 1, aggLen, out) == aggLen;
    aggLen = 0;
    return ok;
  };
  uint32_t total = 0;
  uint32_t workTotal = dinfo.audioSampleCount *
                       (dinfo.audioCodec == 3 ? 2 : 1);
  uint32_t workDone = 0;
  extractPercentShown = -1;
  showExtractProgress(0, workTotal);
  if (dinfo.audioCodec == 3) {
    uint32_t dataBytes = 0;
    for (uint32_t i = 0; i < dinfo.audioSampleCount; i++) {
      if (checkSerialInterrupt()) {
        switchAborted = true;
        free(agg); fclose(out); unlink(path);
        return false;
      }
      dataBytes += api->audioSample(decoder, i, buf, sizeof(audioSampleBuf));
      showExtractProgress(++workDone, workTotal);
    }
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
    if (fwrite(h, 1, 44, out) != 44) { free(agg); fclose(out); return false; }
    total += 44;
  }
  for (uint32_t i = 0; i < dinfo.audioSampleCount; i++) {
    if (checkSerialInterrupt()) {
      switchAborted = true;
      free(agg); fclose(out); unlink(path);
      return false;
    }
    uint32_t n = api->audioSample(decoder, i, buf, sizeof(audioSampleBuf));
    if (!n) { free(agg); fclose(out); return false; }
    if (aggLen + n > aggCap && !flushAgg()) {
      DBG("audio extract write %s errno=%d at %u\n", path,
                    errno, (unsigned)total);
      free(agg); fclose(out);
      return false;
    }
    if (agg) { memcpy(agg + aggLen, buf, n); aggLen += n; }
    else if (fwrite(buf, 1, n, out) != n) { free(agg); fclose(out); return false; }
    total += n;
    showExtractProgress(++workDone, workTotal);
  }
  if (!flushAgg()) { free(agg); fclose(out); return false; }
  free(agg);
  showExtractProgress(workTotal, workTotal);
  uint32_t closeT0 = millis();
  int closeRc = fclose(out);
  Serial.printf("audio extract close %s ms=%u\n", path,
                (unsigned)(millis() - closeT0));
  if (closeRc != 0) {
    DBG("audio extract close %s errno=%d\n", path, errno);
    return false;
  }
  *outBytes = total;
  return true;
}

static bool audioCacheLookup() {
  audioCacheReady = false; audioCacheHit = false; audioCacheBytes = 0;
  snprintf(audioCacheFlash, sizeof(audioCacheFlash),
           "/mnt/spif/spreMp4Audio.tmp");
  snprintf(audioCacheSd, sizeof(audioCacheSd),
           "/mnt/sd0/spreMp4Audio.tmp");
  if (!dinfo.audioPresent || !dinfo.audioSampleCount) return false;
  uint32_t hash = 2166136261u;
  auto mix = [&](const void* p, uint32_t n) {
    const uint8_t* b = (const uint8_t*)p;
    for (uint32_t i = 0; i < n; i++) {
      hash ^= b[i];
      hash *= 16777619u;
    }
  };
  auto mix32 = [&](uint32_t v) { mix(&v, 4); };
  mix(mp4Path, (uint32_t)strlen(mp4Path));
  uint64_t mp4Size = reader.fileSize();
  mix(&mp4Size, 8);
  mix32((uint32_t)dinfo.audioCodec);
  mix32(dinfo.audioRate);
  mix32(dinfo.audioChannels);
  mix32(dinfo.audioSampleCount);
  uint8_t* buf = audioSampleBuf;
  uint32_t count = dinfo.audioSampleCount;
  uint32_t probeIdx[3] = {0, count / 2, count - 1};
  uint32_t probeSize[3] = {0, 0, 0};
  for (int k = 0; k < 3; k++) {
    if (checkSerialInterrupt()) { switchAborted = true; return false; }
    uint32_t n = api->audioSample(decoder, probeIdx[k], buf,
                                  sizeof(audioSampleBuf));
    if (!n) return false;
    probeSize[k] = n;
    mix32(probeIdx[k]);
    mix(buf, n);
  }
  bool fixedSize = probeSize[0] == probeSize[1] &&
                   probeSize[1] == probeSize[2];
  uint32_t total = 0;
  if (fixedSize) {
    total = (dinfo.audioCodec == 3 ? 44 : 0) +
            probeSize[0] * count;
  } else {
    total = dinfo.audioCodec == 3 ? 44 : 0;
    for (uint32_t i = 0; i < count; i++) {
      if (checkSerialInterrupt()) { switchAborted = true; return false; }
      uint32_t n = api->audioSample(decoder, i, buf,
                                    sizeof(audioSampleBuf));
      if (!n) return false;
      showExtractProgress(i + 1, count);
      mix(buf, n);
      total += n;
    }
  }
  snprintf(audioCacheFlash, sizeof(audioCacheFlash),
           "/mnt/spif/spreMp4Audio.%08x.tmp", (unsigned)hash);
  snprintf(audioCacheSd, sizeof(audioCacheSd),
           "/mnt/sd0/spreMp4Audio.%08x.tmp", (unsigned)hash);
  audioCacheBytes = total;
  audioCacheReady = true;
  struct stat st;
  if (stat(audioCacheFlash, &st) == 0 &&
      (uint32_t)st.st_size == total) {
    audioTmpPath = audioCacheFlash;
  } else if (stat(audioCacheSd, &st) == 0 &&
             (uint32_t)st.st_size == total) {
    audioTmpPath = audioCacheSd;
  } else {
    return false;
  }
  audioCacheHit = true;
  audioExtractBytes = total;
  audioExtractMs = 0;
  Serial.printf("audio cache hit tmp=%s bytes=%u (extract skipped)\n",
                audioTmpPath, (unsigned)total);
  return true;
}
static void protectAudioTmp(const char* path) {
  pthread_mutex_lock(&tmpMutex);
  snprintf(tmpProtected, sizeof(tmpProtected), "%s", path);
  for (int i = 0; i < tmpQueueCount;) {
    if (!strcmp(tmpQueue[i], path)) {
      for (int j = i + 1; j < tmpQueueCount; j++) {
        snprintf(tmpQueue[j - 1], sizeof(tmpQueue[0]), "%s",
                 tmpQueue[j]);
        tmpQueueBytes[j - 1] = tmpQueueBytes[j];
      }
      tmpQueueCount--;
    } else i++;
  }
  bool deleting = !strcmp(tmpDeleting, path);
  pthread_mutex_unlock(&tmpMutex);
  if (deleting) {
    uint32_t t0 = millis();
    Serial.printf("audio tmp delete in progress %s, waiting\n", path);
    for (;;) {
      pthread_mutex_lock(&tmpMutex);
      deleting = !strcmp(tmpDeleting, path);
      pthread_mutex_unlock(&tmpMutex);
      if (!deleting) break;
      delay(10);
    }
    Serial.printf("audio tmp delete wait ms=%u\n",
                  (unsigned)(millis() - t0));
  }
}
static void queueOtherAudioTmp() {
  uint32_t t0 = millis();
  static const char* dirs[2] = {"/mnt/spif", "/mnt/sd0"};
  pthread_mutex_lock(&tmpMutex);
  for (int k = 0; k < 2; k++) {
    DIR* dir = opendir(dirs[k]);
    if (!dir) continue;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
      const char* nm = ent->d_name;
      size_t len = strlen(nm);
      if (len < 16 || strncmp(nm, "spreMp4Audio.", 13) ||
          strcmp(nm + len - 4, ".tmp"))
        continue;
      char full[96];
      snprintf(full, sizeof(full), "%s/%s", dirs[k], nm);
      if (!strcmp(full, audioTmpPath)) continue;
      if (!strcmp(full, tmpDeleting)) continue;
      bool queued = false;
      for (int i = 0; i < tmpQueueCount; i++)
        if (!strcmp(tmpQueue[i], full)) queued = true;
      if (queued || tmpQueueCount >= 24) continue;
      struct stat st;
      if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) continue;
      snprintf(tmpQueue[tmpQueueCount], sizeof(tmpQueue[0]), "%s",
               full);
      tmpQueueBytes[tmpQueueCount] =
          stat(full, &st) == 0 ? (uint32_t)st.st_size : 0;
      tmpQueueCount++;
    }
    closedir(dir);
  }
  int queued = tmpQueueCount;
  pthread_cond_signal(&tmpCond);
  pthread_mutex_unlock(&tmpMutex);
  stageScanMs = millis() - t0;
  Serial.printf("audio tmp scan ms=%u queued=%d (delete after start)\n",
                (unsigned)stageScanMs, queued);
}
static void* tmpDeleteWorker(void*) {
  for (;;) {
    char path[96];
    uint32_t bytes = 0;
    pthread_mutex_lock(&tmpMutex);
    while (!tmpQueueCount) pthread_cond_wait(&tmpCond, &tmpMutex);
    snprintf(path, sizeof(path), "%s", tmpQueue[0]);
    bytes = tmpQueueBytes[0];
    for (int j = 1; j < tmpQueueCount; j++) {
      snprintf(tmpQueue[j - 1], sizeof(tmpQueue[0]), "%s",
               tmpQueue[j]);
      tmpQueueBytes[j - 1] = tmpQueueBytes[j];
    }
    tmpQueueCount--;
    bool protect = !strcmp(path, tmpProtected);
    if (!protect) snprintf(tmpDeleting, sizeof(tmpDeleting), "%s", path);
    pthread_mutex_unlock(&tmpMutex);
    if (protect) continue;
    uint32_t t0 = millis();
    int r = unlink(path);
    int e = errno;
    pthread_mutex_lock(&tmpMutex);
    tmpDeleting[0] = 0;
    pthread_mutex_unlock(&tmpMutex);
    if (r == 0)
      Serial.printf("audio tmp removed %s bytes=%u ms=%u\n", path,
                    (unsigned)bytes, (unsigned)(millis() - t0));
    else
      Serial.printf("audio tmp remove failed %s errno=%d ms=%u\n",
                    path, e, (unsigned)(millis() - t0));
  }
  return nullptr;
}
static void startTmpDeleteWorker() {
  if (tmpThreadTried) return;
  tmpThreadTried = true;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 8192);
  tmpThreadOk = pthread_create(&tmpThread, &attr, tmpDeleteWorker,
                               nullptr) == 0;
  pthread_attr_destroy(&attr);
  Serial.printf("audio tmp delete thread %s\n",
                tmpThreadOk ? "ok" : "failed");
  if (!tmpThreadOk) {
    for (;;) {
      char path[96];
      pthread_mutex_lock(&tmpMutex);
      if (!tmpQueueCount) { pthread_mutex_unlock(&tmpMutex); break; }
      snprintf(path, sizeof(path), "%s", tmpQueue[0]);
      for (int j = 1; j < tmpQueueCount; j++)
        snprintf(tmpQueue[j - 1], sizeof(tmpQueue[0]), "%s",
                 tmpQueue[j]);
      tmpQueueCount--;
      pthread_mutex_unlock(&tmpMutex);
      if (unlink(path) == 0)
        Serial.printf("audio tmp removed %s\n", path);
    }
  }
}
static bool spifHasRoom(uint32_t needBytes) {
  struct statvfs v;
  if (statvfs("/mnt/spif", &v) != 0) return true;
  uint64_t freeBytes = (uint64_t)v.f_bavail * v.f_frsize;
  Serial.printf("audio spif free=%llu need=%u\n",
                (unsigned long long)freeBytes, (unsigned)needBytes);
  return freeBytes >= (uint64_t)needBytes + 64 * 1024;
}
static bool extractAudio() {
  if (!dinfo.audioPresent) return false;
  if (audioCacheHit) return true;
  uint32_t t0 = millis();
  reader.resetCounters();
  bool cached = reader.enableCache();
  Serial.printf("audio extract read cache=%u heap free=%u\n",
                (unsigned)reader.cacheCap,
                (unsigned)mallinfo().fordblks);
  bool ok = false;
  if (spifHasRoom(audioCacheBytes)) {
    audioTmpPath = audioCacheFlash;
    protectAudioTmp(audioTmpPath);
    ok = extractAudioTo(audioTmpPath, &audioExtractBytes);
    if (!ok && !switchAborted)
      Serial.println("audio extract flash failed, fallback SD");
  } else {
    Serial.println("audio extract spif no room, SD direct");
  }
  if (!ok && !switchAborted) {
    audioTmpPath = audioCacheSd;
    protectAudioTmp(audioTmpPath);
    ok = extractAudioTo(audioTmpPath, &audioExtractBytes);
  }
  reader.disableCache();
  audioExtractMs = millis() - t0;
  Serial.printf("audio extract tmp=%s bytes=%u ms=%u seeks=%u reads=%u readBytes=%llu cache=%d\n",
                audioTmpPath, (unsigned)audioExtractBytes,
                (unsigned)audioExtractMs, (unsigned)reader.seekCount,
                (unsigned)reader.readCount,
                (unsigned long long)reader.readBytes, cached ? 1 : 0);
  return ok;
}

static uint32_t audioFifoLevel() {
  if (!audioOk || !audioOn) return 0;
  if (!audioStartMs) return 0;
  uint32_t elapsed = millis() - audioStartMs;
  uint64_t consumed = (uint64_t)elapsed * audioBytesPerSec / 1000;
  if (consumed >= audioSuppliedBytes) return 0;
  uint32_t level = audioSuppliedBytes - (uint32_t)consumed;
  return level > audioFifoBytes ? audioFifoBytes : level;
}

static bool feedAudioChunk() {
  if (!audioPendLen) {
    if (audioReadPos >= audioFileSize) { audioEof = true; return false; }
    uint32_t want = AUDIO_CHUNK_BYTES;
    if (want > audioFileSize - audioReadPos)
      want = audioFileSize - audioReadPos;
    int got = (int)fread(audioPend, 1, want, audioFp);
    if (got <= 0) {

      audioReadErrCount++;
      Serial.printf("audio read error at %u/%u errno=%d, reopen\n",
                    (unsigned)audioReadPos, (unsigned)audioFileSize,
                    errno);
      fclose(audioFp);
      audioFp = fopen(audioTmpPath, "rb");
      if (audioFp) fseek(audioFp, (long)audioReadPos, SEEK_SET);
      audioNextRecoverMs = millis() + 500;
      return false;
    }
    audioPendLen = (uint32_t)got;
    audioReadPos += (uint32_t)got;
  }
  err_t e = audio->writeFrames(AudioClass::Player0, audioPend,
                               audioPendLen);
  if (e == AUDIOLIB_ECODE_SIMPLEFIFO_ERROR) {
    if (!audioFullSinceMs) audioFullSinceMs = millis();
    return false;
  }
  if (e != AUDIOLIB_ECODE_OK) {

    Serial.printf("audio writeFrames error=%d at %u, recover\n",
                  (int)e, (unsigned)audioAcceptedPos);
    audioRecoverPending = true;
    return false;
  }
  audioSuppliedBytes += audioPendLen;
  audioAcceptedPos += audioPendLen;
  audioPendLen = 0;
  audioFullSinceMs = 0;
  audioLastFeedMs = millis();
  audioFeedCount++;
  if (audioReadPos >= audioFileSize) audioEof = true;
  return true;
}
static bool initAudioPlayer();
static bool startAudioAt(uint32_t resumePos) {
  if (!audioOk || !audioOn || audioFailed || !audio) return false;
  if (audioFp) { fclose(audioFp); audioFp = nullptr; }
  audioFp = fopen(audioTmpPath, "rb");
  if (!audioFp) {
    DBG("audio tmp fopen %s errno=%d\n", audioTmpPath, errno);
    return false;
  }
  fseek(audioFp, 0, SEEK_END);
  long sz = ftell(audioFp);
  audioFileSize = sz > 0 ? (uint32_t)sz : audioExtractBytes;
  if (resumePos > audioFileSize) resumePos = audioFileSize;
  fseek(audioFp, (long)resumePos, SEEK_SET);
  if (dinfo.audioCodec == 3 && dinfo.audioRate && dinfo.audioChannels) {
    audioBytesPerSec = dinfo.audioRate * dinfo.audioChannels * 2;
  } else if (audioFileSize && audioDurMs) {
    audioBytesPerSec = (uint32_t)((uint64_t)audioFileSize * 1000 / audioDurMs);
  }
  if (!audioBytesPerSec) audioBytesPerSec = 8000;
  audioFeedIntervalMs = AUDIO_CHUNK_BYTES * 1000 / audioBytesPerSec;
  audioEof = resumePos >= audioFileSize;
  audioStopped = false; audioAttention = false;
  audioSuppliedBytes = 0; audioStartMs = 0;
  if (!resumePos) audioFeedCount = 0;
  audioPendLen = 0;
  audioReadPos = resumePos;
  audioAcceptedPos = resumePos;
  audioFullSinceMs = 0;
  audioRecoverPending = false;

  while (!audioEof) {
    if (checkSerialInterrupt()) return false;
    if (!feedAudioChunk()) break;
    if (audioRecoverPending) break;
  }
  audioAttention = false;
  err_t e = audio->setVolume(0);
  if (e != AUDIOLIB_ECODE_OK) return audioFail("setVolume", e);
  e = audio->startPlayer(AudioClass::Player0);
  if (e != AUDIOLIB_ECODE_OK) {
    audioInitedCodec = -1; audioInitedRate = 0; audioInitedCh = 0;
    audioPlaying = false;
    return audioFail("startPlayer", e);
  }
  audioPlaying = true;
  if (!resumePos) { playBaseMs = millis(); playBaseFrame = dinfo.frameIndex; }
  audioResumeMs = audioBytesPerSec ? (uint32_t)((uint64_t)resumePos * 1000 / audioBytesPerSec) : 0;
  audioStartMs = millis(); lastAudioMs = millis();
  audioLastFeedMs = millis();
  DBG("audio start codec=%d rate=%u ch=%u file=%u fifo=%u preload=%u feed=%ums eof=%d pos=%u\n",
                dinfo.audioCodec, (unsigned)dinfo.audioRate,
                (unsigned)dinfo.audioChannels, (unsigned)audioFileSize,
                (unsigned)audioFifoBytes, (unsigned)audioSuppliedBytes,
                (unsigned)audioFeedIntervalMs, audioEof ? 1 : 0,
                (unsigned)resumePos);
  return true;
}
static bool startAudio() {
  audioRecoverCount = 0;
  audioNextRecoverMs = 0;
  return startAudioAt(0);
}
static bool resumeAudioAtVideo() {
  audioRecoverCount = 0;
  audioNextRecoverMs = 0;
  uint32_t fileSize = audioFileSize ? audioFileSize : audioExtractBytes;
  uint32_t resume = 0;
  if (fileSize && dinfo.sampleCount)
    resume = (uint32_t)((uint64_t)fileSize * dinfo.frameIndex /
                        dinfo.sampleCount);
  if (dinfo.audioCodec == 3 && dinfo.audioRate && dinfo.audioChannels) {
    uint32_t frameBytes = dinfo.audioChannels * 2;
    resume -= resume % frameBytes;
  } else if (resume && resume < fileSize) {
    FILE* f = fopen(audioTmpPath, "rb");
    if (f) {
      fseek(f, (long)resume, SEEK_SET);
      uint8_t b[4096];
      int got = (int)fread(b, 1, sizeof(b), f);
      fclose(f);
      for (int i = 0; i + 1 < got; i++) {
        if (b[i] == 0xFF && (b[i + 1] & 0xE6) == 0xE2) {
          resume += (uint32_t)i;
          break;
        }
      }
    }
  }
  Serial.printf("audio resume frame=%u/%u pos=%u/%u\n",
                (unsigned)dinfo.frameIndex, (unsigned)dinfo.sampleCount,
                (unsigned)resume, (unsigned)fileSize);
  return startAudioAt(resume);
}

static bool recoverAudio(const char* reason) {
  if (!audioOk || !audioOn || audioFailed || !audio) return false;
  uint32_t level = audioFifoLevel();
  uint32_t resume = audioAcceptedPos > level
                        ? audioAcceptedPos - level : 0;
  if (dinfo.audioCodec == 3) resume = 0;
  audioRecoverCount++;
  Serial.printf("audio recover #%u reason=%s pos=%u/%u\n",
                (unsigned)audioRecoverCount, reason,
                (unsigned)resume, (unsigned)audioFileSize);
  stopAudioNow();
  audioStopped = false;
  audioAttention = false;
  if (!initAudioPlayer()) {

    audioFailed = false;
    audioRecoverPending = true;
    audioNextRecoverMs = millis() + 2000;
    return false;
  }

  if (dinfo.audioCodec != 3 && resume && resume < audioFileSize) {
    FILE* f = fopen(audioTmpPath, "rb");
    if (f) {
      fseek(f, (long)resume, SEEK_SET);
      uint8_t b[4096];
      int got = (int)fread(b, 1, sizeof(b), f);
      fclose(f);
      for (int i = 0; i + 1 < got; i++) {
        if (b[i] == 0xFF && (b[i + 1] & 0xE6) == 0xE2) {
          resume += (uint32_t)i;
          break;
        }
      }
    }
  }
  audioNextRecoverMs = millis() + 2000;
  return startAudioAt(resume);
}
static void loopAudio() {
  if (Serial.available()) return;
  if (!audioOk || !audioOn || audioFailed || !audio || !audioFp) return;
  uint32_t now = millis();
  if (audioAttention) {
    int code = audioAttentionCode;
    int sub = audioAttentionSub;
    audioAttention = false;
    Serial.printf("audio attention code=%d sub=%d\n", code, sub);
    if (sub == 5) {

      audioSuppliedBytes = 0;
      audioStartMs = now;
      audioLastFeedTryMs = 0;
    } else if (sub == 6) {

    } else if (code >= 2 && audioPlaying && !audioEof) {

      audioRecoverPending = true;
    }
    if (audioEof && !audioPendLen && audioPlaying) {
      err_t se = audio->stopPlayer(AudioClass::Player0);
      audioPlaying = false;
      audioStopped = true;
      DBG("audio attention code=%d sub=%d eof: stopPlayer err=%d\n",
                    code, sub, (int)se);
      return;
    }
  }
  if (!audioStartMs || audioStopped) return;
  if (audioRecoverPending && now >= audioNextRecoverMs) {
    recoverAudio("error");
    return;
  }

  if (audioPlaying && !audioEof && audioLastFeedMs &&
      now - audioLastFeedMs > 10000 && now >= audioNextRecoverMs) {
    recoverAudio("watchdog");
    return;
  }
  if (audioEof && !audioPendLen) return;
  if (now < audioNextRecoverMs && audioReadErrCount) return;
  if (now - audioLastFeedTryMs < 20) return;
  audioLastFeedTryMs = now;
  for (int i = 0; i < 8; i++) {
    if (!feedAudioChunk()) break;
    if (audioRecoverPending) break;
    if (audioEof && !audioPendLen) break;
  }
}
static bool setupAudio() {
  audioOk = false; audioStartMs = 0;
  audioSuppliedBytes = 0; audioFeedCount = 0; audioFileSize = 0;
  if (!audioOn) {
    DBG("audio: off (key a) present=%d codec=%d samples=%u\n",
        dinfo.audioPresent, dinfo.audioCodec,
        (unsigned)dinfo.audioSampleCount);
    api->freeAudioSamples(decoder);
    return false;
  }
  if (!dinfo.audioPresent) {
    if (dinfo.error[0])
      Serial.printf("audio: none (%s)\n", dinfo.error);
    else
      DBGLN("audio: none (video only)");
    api->freeAudioSamples(decoder);
    return false;
  }
  DBG("audio codec=%d rate=%u ch=%u samples=%u\n",
                dinfo.audioCodec, (unsigned)dinfo.audioRate,
                (unsigned)dinfo.audioChannels,
                (unsigned)dinfo.audioSampleCount);
  if (dinfo.audioRate)
    audioDurMs = (uint32_t)((uint64_t)dinfo.audioSampleCount * 1152 *
                            1000 / dinfo.audioRate);
  if (dinfo.audioCodec == 1) {
    DBGLN("audio AAC: MP3/WAV only, reconvert (MP3 32kHz mono), video only");
    api->freeAudioSamples(decoder);
    return false;
  }

  extractProgressBase = 0;
  extractProgressRange = 100;
  extractSerialPercent = -1;
  extractPhase = "cache check";
  stageCacheMs = 0; stageExtractMs = 0; stageScanMs = 0;
  stageInitMs = 0; stagePreallocMs = 0; stagePreloadMs = 0;
  Serial.printf("audio cache check start file=%s samples=%u\n",
                mp4Path, (unsigned)dinfo.audioSampleCount);
  uint32_t audioSetupT0 = millis();
  reader.resetCounters();
  bool cached = audioCacheLookup();
  stageCacheMs = millis() - audioSetupT0;
  Serial.printf("audio cache check ms=%u seeks=%u reads=%u hit=%d\n",
                (unsigned)stageCacheMs, (unsigned)reader.seekCount,
                (unsigned)reader.readCount, cached ? 1 : 0);
  if (cached) protectAudioTmp(audioTmpPath);
  if (switchAborted) { api->freeAudioSamples(decoder); return false; }
  if (!cached && !switchBarActive) {
    waitDrawIdle();
    snprintf(extractTitle, sizeof(extractTitle), "extracting...");
    lastBarW = -1;
    ili9341->drawColorBars();
    extractPercentShown = -1;
    progressDialogActive = true;
    progressDialogStartMs = millis();
    ili9341->drawProgressDialog(extractTitle, 0);
  }
  extractProgressBase = 0;
  extractProgressRange = 100;
  extractPhase = "extract";
  extractSerialPercent = -1;
  if (!cached)
    Serial.printf("audio extract start file=%s samples=%u\n",
                  mp4Path, (unsigned)dinfo.audioSampleCount);
  uint32_t extractT0 = millis();
  bool extracted = extractAudio();
  stageExtractMs = cached ? 0 : millis() - extractT0;
  Serial.printf("audio %s done bytes=%u ms=%u\n",
                cached ? "cache check" : "extract",
                (unsigned)audioExtractBytes,
                (unsigned)(millis() - audioSetupT0));
  api->freeAudioSamples(decoder);
  if (switchAborted) return false;
  if (!extracted) { DBGLN("audio extract failed, video only"); return false; }
  queueOtherAudioTmp();
  if (!cached && !switchBarActive) {

    showExtractProgress(1, 1);
    while (millis() - progressDialogStartMs < 500) {
      if (checkSerialInterrupt()) { switchAborted = true; return false; }
      delay(10);
    }
    progressDialogActive = false;

    drawCurrentLcd();
    waitDrawIdle();
  }
  uint32_t initT0 = millis();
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
      DBG("audio setPlayerMode fifo=%u err=%d, fallback default\n",
                    (unsigned)AUDIO_FIFO_BYTES, (int)e);
      audioFifoBytes = 160 * 1024;
      e = audio->setPlayerMode(AS_SETPLAYER_OUTPUTDEVICE_SPHP,
                               AS_SP_DRV_MODE_LINEOUT);
    } else {
      audioFifoBytes = AUDIO_FIFO_BYTES;
    }
    DBG("audio fifo player0=%u player1=%u\n",
                  (unsigned)audioFifoBytes, (unsigned)AUDIO_CHUNK_BYTES);
    if (e != AUDIOLIB_ECODE_OK) return audioFail("setPlayerMode", e);
  } else {
    stopAudioNow();
  }
  if (!initAudioPlayer()) return false;
  stageInitMs = millis() - initT0;
  Serial.printf("audio init ms=%u\n", (unsigned)stageInitMs);
  audioOk = true;
  return true;
}
static bool initAudioPlayer() {
  uint8_t codec = dinfo.audioCodec == 3 ? AS_CODECTYPE_WAV
                                            : AS_CODECTYPE_MP3;

  uint32_t ch = codec == AS_CODECTYPE_MP3 ? AS_CHANNEL_MONO
                : dinfo.audioChannels == 2 ? AS_CHANNEL_STEREO
                                            : AS_CHANNEL_MONO;
  uint32_t initRate = dinfo.audioRate ? dinfo.audioRate : 32000;
  err_t e = audio->initPlayer(AudioClass::Player0, codec, "/mnt/spif/BIN",
                        initRate, (uint8_t)ch);
  DBG("audio initPlayer dsp=/mnt/spif/BIN err=%d\n", (int)e);
  if (e != AUDIOLIB_ECODE_OK) {
    e = audio->initPlayer(AudioClass::Player0, codec, "/mnt/sd0/BIN",
                          initRate, (uint8_t)ch);
    DBG("audio initPlayer dsp=/mnt/sd0/BIN err=%d\n", (int)e);
  }
  if (e != AUDIOLIB_ECODE_OK) {
    audioInitedCodec = -1; audioInitedRate = 0; audioInitedCh = 0;
    return audioFail("initPlayer (BIN in spif or sd0)", e);
  }
  audioInitedCodec = (int)codec; audioInitedRate = dinfo.audioRate;
  audioInitedCh = ch;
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
  DBGLN("ls /mnt/sd0 sample.*.mp4:");
  int seen = 0;
  DIR* dir = opendir("/mnt/sd0");
  if (dir) {
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
      if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, ".."))
        continue;
      seen++;
      DBG(" ls entry=%s\n", ent->d_name);
      char full[96];
      snprintf(full, sizeof(full), "/mnt/sd0/%s", ent->d_name);
      struct stat st;
      if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) continue;
      addMp4File(ent->d_name);
    }
    closedir(dir);
  } else {
    DBG(" ls: opendir /mnt/sd0 error=%d, fallback SD.open\n",
                  errno);
    File root = SD.open("/");
    if (!root) { DBGLN(" ls: SD root open error"); return; }
    while (true) {
      File entry = root.openNextFile();
      if (!entry) break;
      const char* nm = entry.name();
      seen++;
      DBG(" ls entry=%s dir=%d\n", nm ? nm : "(null)",
                    entry.isDirectory() ? 1 : 0);
      if (!entry.isDirectory()) addMp4File(nm);
      entry.close();
    }
    root.close();
  }
  DBG(" ls entries=%d matched=%d\n", seen, presentCount);

  for (int i = 0; i < presentCount; i++)
    for (int j = i + 1; j < presentCount; j++)
      if (strcmp(mp4List[j], mp4List[i]) < 0) {
        char tmp[64];
        snprintf(tmp, sizeof(tmp), "%s", mp4List[i]);
        snprintf(mp4List[i], sizeof(mp4List[0]), "%s", mp4List[j]);
        snprintf(mp4List[j], sizeof(mp4List[0]), "%s", tmp);
      }
  for (int i = 0; i < presentCount; i++) {
    DBG(" file %d=%s\n", i + 1, mp4List[i]);
    if (!strcmp(mp4List[i], "sample.mp4")) defaultFile = i;
  }
  if (!presentCount) DBGLN(" file none (sample.*.mp4)");
}
static bool openSelectedFile(bool showBar = false);
static void printFileList();
static bool openFailed(const char* reason, bool showBar) {
  Serial.printf("open error: %s file=%s errno=%d heap free=%u\n",
                reason, mp4Path, errno,
                (unsigned)mallinfo().fordblks);
  if (presentCount > 0 &&
      strcmp(mp4Path, mp4List[defaultFile]) != 0) {
    snprintf(mp4Path, sizeof(mp4Path), "%s", mp4List[defaultFile]);
    Serial.printf("fallback file=%s (not stopping)\n", mp4Path);
    if (switchBarActive) beginSwitchBar(mp4Path);
    return openSelectedFile(showBar);
  }
  switchBarActive = false; progressDialogActive = false;
  ili9341->drawText("open error", 8, 220);
  printFileList();
  Serial.println("press 1-9 to open another file");
  return false;
}
static bool openSelectedFile(bool showBar) {
  switchAborted = false;
  if (showBar && !switchBarActive) beginSwitchBar(mp4Path);
  waitDrawIdle();

  free(backBuf); backBuf = nullptr; backBufCap = 0;
  decoderReady = false; haveFrame = false; playBaseMs = 0;
  nextDisplayMs = 0; displayStride = 1; emaDecMs = 0; emaDrawMs = 0;
  dispCount = 0; dispStartMs = 0;
  fps10 = 0; fpsWindowStart = 0; fpsWindowCount = 0; fpsUpdated = false;
  syncSkipCount = 0; audioFeedCount = 0; lastBehind = 0;
  lastDecMs = 0; lastDrawMs = 0; avgFps10 = 0;
  audioFailed = false;
  if (audioFp) { fclose(audioFp); audioFp = nullptr; }
  stopAudioNow();
  audioOk = false; audioStopped = true; audioStartMs = 0;
  audioSuppliedBytes = 0; audioFeedCount = 0; audioFileSize = 0;
  audioAttention = false; audioEof = false;
  audioPendLen = 0; audioReadPos = 0; audioAcceptedPos = 0;
  audioRecoverPending = false; audioRecoverCount = 0;
  audioReadErrCount = 0; audioNextRecoverMs = 0; lastBarW = -1;
  refStore.f.close(); refStore.opened = false;
  DBG("heap free=%u (before open %s)\n",
                (unsigned)mallinfo().fordblks, mp4Path);
  reader.disableCache();
  reader.f.close(); reader.cur = ~0ULL; reader.sizeKnown = false;
  reader.f = SD.open(mp4Path);
  if (reader.f) {
    reader.sizeCache = reader.f.size();
    reader.sizeKnown = true;
  }
  if (!reader.f) return openFailed("SD open failed (not found?)", showBar);
  DBG("%s %u bytes\n", mp4Path, (unsigned)reader.f.size());
  if (!api) return openFailed("MP4DEC not loaded", showBar);
  if (decoder) { api->destroy(decoder); decoder = nullptr; }
  decoder = api->create(nullptr);
  if (!decoder)
    return openFailed("out of memory in decoder create", showBar);
  bool opened = api->open(decoder);
  refreshInfo();
  for (uint32_t i = 0; decoder && i < dinfo.boxCount; i++) {
    char bt[8]; uint64_t bp, bs;
    api->box(decoder, i, bt, &bp, &bs);
    DBG("box %s pos=%u size=%u\n", bt, (unsigned)bp, (unsigned)bs);
  }
  if (!opened) {
    if (api && decoder) api->freeAudioSamples(decoder);
    char reason[192];
    snprintf(reason, sizeof(reason), "decoder open: %s",
             dinfo.error[0] ? dinfo.error : "unknown");
    return openFailed(reason, showBar);
  }
  DBG("video %ux%u profile=%u codec=%s samples=%u/%u fps=%u.%02u\n",
                (unsigned)dinfo.width, (unsigned)dinfo.height,
                (unsigned)dinfo.profile, dinfo.codec,
                (unsigned)dinfo.sampleCount,
                (unsigned)dinfo.totalSampleCount,
                (unsigned)(dinfo.fps100 / 100),
                (unsigned)(dinfo.fps100 % 100));
  if (dinfo.truncated)
    Serial.printf("warning: sample table truncated video %u/%u audio %u/%u\n",
                  (unsigned)dinfo.sampleCount,
                  (unsigned)dinfo.totalSampleCount,
                  (unsigned)dinfo.audioSampleCount,
                  (unsigned)dinfo.audioTotalSampleCount);
  {
    int div = dinfo.width > 320 ? 2 : 1;
    int srcW = (int)dinfo.width / div, srcH = (int)dinfo.height / div;
    if (srcW > 320) srcW = 320;
    if (srcH > 240) srcH = 240;
    int outW = 0, outH = 0, outX = 0, outY = 0;
    lcdGeometry(srcW, srcH, videoAvailH(), outX, outY, outW, outH);
    DBG("output %dx%d at %d,%d from %dx%d (ratio kept)\n",
                  outW, outH, outX, outY, srcW, srcH);
    char ob[32];
    snprintf(ob, sizeof(ob), "%dx%d", outW, outH);
    ili9341->drawText(ob, 8, 220);
  }
  if (dinfo.spillNeeded && !refStore.openFile()) {
    api->freeAudioSamples(decoder);
    return openFailed("linaRef.tmp open failed", showBar);
  }
  uint32_t heapFree = (uint32_t)mallinfo().fordblks;
  DBG("heap free=%u need=%u\n", (unsigned)heapFree,
                (unsigned)dinfo.estimatedHeapBytes);

  if ((dinfo.width > 320 || dinfo.height > 240) &&
      heapFree < dinfo.estimatedHeapBytes) {

    DBG("%ux%u muri: heap %u < need %u (Memory 1152KB audio)\n",
                  (unsigned)dinfo.width, (unsigned)dinfo.height,
                  (unsigned)heapFree, (unsigned)dinfo.estimatedHeapBytes);
    lastBarW = -1;
    ili9341->fillRect(0, 0, 320, 240, 0x0000);
    char mb[40];
    snprintf(mb, sizeof(mb), "%ux%u muri", (unsigned)dinfo.width,
             (unsigned)dinfo.height);
    ili9341->drawText(mb, 8, 110);
    for (int i = 0; i < 80; i++) {
      if (checkSerialInterrupt()) {
        switchAborted = true;
        switchBarActive = false; progressDialogActive = false;
        return false;
      }
      delay(10);
    }
    if (presentCount > 0 &&
        strcmp(mp4Path, mp4List[defaultFile]) != 0) {
      snprintf(mp4Path, sizeof(mp4Path), "%s", mp4List[defaultFile]);
      DBG("fallback file=%s (not stopping)\n", mp4Path);
      if (switchBarActive) beginSwitchBar(mp4Path);
      return openSelectedFile(showBar);
    }
    switchBarActive = false; progressDialogActive = false;
    printFileList();
    Serial.println("press 1-9 to open another file");
    return false;
  }
  decoderReady = true;
  uint32_t firstT0 = millis();
  loopVideo();
  uint32_t firstFrameMs = millis() - firstT0;
  setupAudio();
  uint32_t preallocT0 = millis();
  if (!switchAborted && api->version >= 3 && api->preallocate)
    api->preallocate(decoder);
  stagePreallocMs = millis() - preallocT0;
  if (switchAborted) {
    switchBarActive = false; progressDialogActive = false;
    return false;
  }
  if (switchBarActive) {

    extractProgressBase = 0; extractProgressRange = 100;
    showExtractProgress(1, 1);
    while (millis() - progressDialogStartMs < 500) {
      if (checkSerialInterrupt()) {
        switchAborted = true;
        switchBarActive = false; progressDialogActive = false;
        return false;
      }
      delay(10);
    }
    switchBarActive = false; progressDialogActive = false;
    if (haveFrame) { drawCurrentLcd(); waitDrawIdle(); }
  }

  playBaseMs = millis(); playBaseFrame = dinfo.frameIndex;
  uint32_t preloadT0 = millis();
  startAudio();
  stagePreloadMs = millis() - preloadT0;
  Serial.printf("open timing file=%s firstFrameMs=%u cacheMs=%u extractMs=%u tmpScanMs=%u initMs=%u preallocMs=%u preloadMs=%u heap free=%u\n",
                mp4Path, (unsigned)firstFrameMs,
                (unsigned)stageCacheMs, (unsigned)stageExtractMs,
                (unsigned)stageScanMs, (unsigned)stageInitMs,
                (unsigned)stagePreallocMs, (unsigned)stagePreloadMs,
                (unsigned)mallinfo().fordblks);
  startTmpDeleteWorker();
  return true;
}
static void printFileList() {
  for (int i = 0; i < presentCount; i++)
    Serial.printf(" file %d=%s\n", i + 1, mp4List[i]);
}
static void pollSerial() {
  if (!ili9341) return;
  for (;;) {
    char c = 0;
    if (pendingKey) {
      c = pendingKey; pendingKey = 0;
    } else {
      while (Serial.available()) {
        char k = (char)Serial.read();
        if (k == '\r' || k == '\n' || k < 0x20 || k > 0x7e) continue;
        c = k;
        break;
      }
      if (!c) return;
    }
    DBG("serial key=%c\n", c);
    if (c == 'd') {
      debugOn = !debugOn;
      Serial.printf("debug=%d\n", debugOn ? 1 : 0);

      if (decoderReady && haveFrame && !switchBarActive) {
        waitDrawIdle();
        drawCurrentLcd();
        waitDrawIdle();
      }
    } else if (c == 'a') {
      audioOn = !audioOn;
      Serial.printf("audio=%d\n", audioOn ? 1 : 0);
      if (!audioOn && audioOk && audio) stopAudioNow();
      if (audioOn && audioOk) resumeAudioAtVideo();
      else if (audioOn) openSelectedFile(true);
    } else if (c >= '1' && c <= '9') {

      bool known = c - '1' < presentCount;
      if (known) {
        snprintf(mp4Path, sizeof(mp4Path), "%s", mp4List[c - '1']);
        Serial.printf("file=%s\n", mp4Path);
        beginSwitchBar(mp4Path);
      }
      collectMp4Files();
      if (c - '1' >= presentCount) {
        Serial.printf("file %c not in list (%d files)\n", c, presentCount);
        printFileList();
        if (known) {
          switchBarActive = false; progressDialogActive = false;
          if (haveFrame) { drawCurrentLcd(); waitDrawIdle(); }
          if (audioOk && audioOn && !audioFailed) startAudio();
        }
      } else {
        if (strcmp(mp4Path, mp4List[c - '1']) != 0 || !known) {
          snprintf(mp4Path, sizeof(mp4Path), "%s", mp4List[c - '1']);
          Serial.printf("file=%s\n", mp4Path);
          beginSwitchBar(mp4Path);
        }
        openSelectedFile(true);
        printFileList();
      }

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
#endif
