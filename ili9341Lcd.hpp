#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#ifndef ARDUINO_ARCH_SPRESENSE
#include "test/stubs/ArduinoStub.h"
#include "test/stubs/LovyanGFX.hpp"
#else
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <cxd56_spi.h>
#include <chip/hardware/cxd5602_memorymap.h>
#endif

static inline void fitLcdSize(int srcW, int srcH, int& dstW, int& dstH) {
  if (srcW <= 0 || srcH <= 0) { dstW = 0; dstH = 0; return; }
  if (320 * srcH <= 240 * srcW) {
    dstW = 320;
    dstH = (srcH * 320 + srcW / 2) / srcW;
  } else {
    dstH = 240;
    dstW = (srcW * 240 + srcH / 2) / srcH;
  }
  if (dstW < 1) dstW = 1;
  if (dstW > 320) dstW = 320;
  if (dstH < 1) dstH = 1;
  if (dstH > 240) dstH = 240;
}

static inline void expandRowNearest(const uint16_t* src, uint16_t* dst,
                                    int dstW, const int16_t* xmap) {
  for (int dx = 0; dx < dstW; dx++) dst[dx] = src[xmap[dx]];
}

static inline void expandRow2x(const uint16_t* src, uint16_t* dst, int srcW) {
  for (int sx = 0; sx < srcW; sx++) {
    uint16_t v = src[sx];
    dst[sx * 2] = v;
    dst[sx * 2 + 1] = v;
  }
}

class ili9341Lcd : public lgfx::LGFX_Device {
 public:
  static const int WIDTH = 320;
  static const int HEIGHT = 240;

  ili9341Lcd() {
    {
      auto cfg = bus_.config();
      cfg.spi_port = 4;
      cfg.spi_mode = 0;
      cfg.freq_write = 40 * 1000 * 1000;
      cfg.freq_read = 40 * 1000 * 1000;
      cfg.pin_sclk = 13;
      cfg.pin_miso = 12;
      cfg.pin_mosi = 11;
      cfg.pin_dc = 9;
      bus_.config(cfg);
      panel_.setBus(&bus_);
    }
    {
      auto cfg = panel_.config();
      cfg.pin_cs = 10;
      cfg.pin_rst = 8;
      cfg.panel_width = 240;
      cfg.panel_height = 320;
      panel_.config(cfg);
    }
    setPanel(&panel_);
  }

  bool begin() {
    init();
    setRotation(1);

    setTextColor(0xFFFF, 0x0000);
    setTextSize(1);
    fillScreen(0);
    lastFps10_ = -1;
    geomValid_ = false;
    return true;
  }
  int width() { return WIDTH; }
  int height() { return HEIGHT; }
  void fillRect(int x, int y, int w, int h, uint16_t color) {
    lgfx::LGFX_Device::fillRect(x, y, w, h, color);
  }
  void present() {}

  void drawColorBars() {
    fillRect(0,   0, 80, HEIGHT, 0xF800);
    fillRect(80,  0, 80, HEIGHT, 0x07E0);
    fillRect(160, 0, 80, HEIGHT, 0x001F);
    fillRect(240, 0, 80, HEIGHT, 0xFFFF);
    geomValid_ = false;
    lastFps10_ = -1;
  }

  void beginFrame(int x, int y, int w, int h) {
    frameX_ = x; frameY_ = y; frameW_ = w; frameH_ = h;
    frameRow_ = 0;
    frameOpen_ = true;
    lastFps10_ = -1; lastSrcW_ = -1;
    if (!geomValid_ || x != lastX_ || y != lastY_ ||
        w != lastW_ || h != lastH_) {
      fillScreen(0);
      geomValid_ = true;
      lastX_ = x; lastY_ = y; lastW_ = w; lastH_ = h;
    }
    startWrite();
    setAddrWindow(x, y, w, h);
#if defined(ARDUINO_ARCH_SPRESENSE)
    volatile uint32_t* sr = spiSr();
    volatile uint32_t* cr0 = spiCr0();
    while (!(*sr & SPI_SR_TFE)) {}
    cr0Saved_ = *cr0;
    *cr0 = cr0Saved_ | 8;
    digitalWrite(9, HIGH);
#endif
  }
  void pushStripRows(int w, int rows, const uint16_t* pixels, int scale) {
    (void)scale;
    if (!frameOpen_ || w <= 0 || rows <= 0) return;
    if (frameRow_ + rows > frameH_) rows = frameH_ - frameRow_;
    if (rows <= 0) return;
    static uint16_t buf[WIDTH * 16];
    int total = w * rows;
    int done = 0;
    int y = frameY_ + frameRow_;
    while (done < total) {
      int n = total - done;
      if (n > WIDTH * 16) n = WIDTH * 16;
      int chunkRows = n / w;
      if (chunkRows < 1) chunkRows = 1;
      n = chunkRows * w;
      for (int i = 0; i < n; i++) {
        uint16_t v = pixels[done + i];
        buf[i] = (uint16_t)((v >> 8) | (v << 8));
      }
      pushImage(frameX_, y, w, chunkRows, buf);
      y += chunkRows;
      done += n;
    }
    frameRow_ += rows;
  }

  void pushStripRowsBE(int w, int rows, const uint16_t* pixelsBE) {
    if (!frameOpen_ || w <= 0 || rows <= 0) return;
    if (frameRow_ + rows > frameH_) rows = frameH_ - frameRow_;
    if (rows <= 0) return;
#if defined(ARDUINO_ARCH_SPRESENSE)
    volatile uint32_t* sr = spiSr();
    volatile uint32_t* dr = spiDr();
    int n = w * rows;
    for (int i = 0; i < n; i++) {
      while (!(*sr & SPI_SR_TNF)) {}
      *dr = __builtin_bswap16(pixelsBE[i]);
    }
#else
    writePixels(pixelsBE, (uint32_t)(w * rows), false);
#endif
    frameRow_ += rows;
  }
  void endFrame() {
    if (!frameOpen_) return;
    frameOpen_ = false;
#if defined(ARDUINO_ARCH_SPRESENSE)
    volatile uint32_t* sr = spiSr();
    while (!(*sr & SPI_SR_TFE)) {}
    *spiCr0() = cr0Saved_;
#endif
    endWrite();
  }
  void pushStrip(int x, int y, int w, int rows, const uint16_t* pixels,
                 int scale) {
    beginFrame(x, y, w, rows);
    pushStripRows(w, rows, pixels, scale);
    endFrame();
  }

  void drawText(const char* text, int x, int y) {
    drawString(text, x, y);
  }

  void drawFps(int fps10, int srcW = 0, int srcH = 0,
               int outW = 0, int outH = 0) {

    static const char spinChars[4] = {'|', '/', '-', '\\'};
    char spin = spinChars[spinIndex_ & 3];
    spinIndex_++;
    if (fps10 == lastFps10_ && srcW == lastSrcW_ && srcH == lastSrcH_ &&
        outW == lastOutW_ && outH == lastOutH_ && spin == lastSpin_)
      return;
    lastSpin_ = spin;
    lastFps10_ = fps10;
    lastSrcW_ = srcW; lastSrcH_ = srcH;
    lastOutW_ = outW; lastOutH_ = outH;
    char buf[48];
    if (srcW > 0 && outW > 0)
      snprintf(buf, sizeof(buf), "[%c] %d.%d fps (%dx%d => %dx%d)",
               spin, fps10 / 10, fps10 % 10, srcW, srcH, outW, outH);
    else
      snprintf(buf, sizeof(buf), "[%c] %d.%d fps", spin,
               fps10 / 10, fps10 % 10);

    drawString(buf, 2, HEIGHT - 10);
  }

 private:
#if defined(ARDUINO_ARCH_SPRESENSE)
  static volatile uint32_t* spiSr() {
    return (volatile uint32_t*)(CXD56_IMG_SPI_BASE + CXD56_SPI_SR_OFFSET);
  }
  static volatile uint32_t* spiDr() {
    return (volatile uint32_t*)(CXD56_IMG_SPI_BASE + CXD56_SPI_DR_OFFSET);
  }
  static volatile uint32_t* spiCr0() {
    return (volatile uint32_t*)(CXD56_IMG_SPI_BASE + CXD56_SPI_CR0_OFFSET);
  }
  uint32_t cr0Saved_ = 0;
#endif
  lgfx::Panel_ILI9341 panel_;
  lgfx::Bus_SPI bus_;
  bool frameOpen_ = false;
  int frameX_ = 0, frameY_ = 0, frameW_ = 0, frameH_ = 0, frameRow_ = 0;
  bool geomValid_ = false;
  int lastX_ = 0, lastY_ = 0, lastW_ = 0, lastH_ = 0;
  int lastFps10_ = -1;
  int lastSrcW_ = -1, lastSrcH_ = -1, lastOutW_ = -1, lastOutH_ = -1;
  int spinIndex_ = 0;
  char lastSpin_ = 0;
};
