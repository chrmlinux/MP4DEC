#pragma once
#include <cstdint>
#include <cstddef>
struct Ili9341Host {
  void* (*mallocFn)(size_t);
  void (*freeFn)(void*);
  void* (*memcpyFn)(void*, const void*, size_t);
  void* (*memsetFn)(void*, int, size_t);
  void* (*memmoveFn)(void*, const void*, size_t);
  int (*memcmpFn)(const void*, const void*, size_t);
  size_t (*strlenFn)(const char*);
  int (*vsnprintfFn)(char*, size_t, const char*, __builtin_va_list);
  uint32_t (*millisFn)();
  void (*delayFn)(uint32_t);
  void (*gpioModeFn)(int pin, int mode);
  void (*gpioWriteFn)(int pin, int value);
  bool (*spiSetupFn)();
  void (*spiLockFn)();
  void (*spiUnlockFn)();
  void (*spiWriteBytesFn)(const uint8_t* buf, uint32_t len);
  void (*spiWriteWordsBEFn)(const uint16_t* buf, uint32_t count);
  bool (*dmaAvailableFn)();
  bool (*dmaPushFn)(const uint16_t* buf, uint32_t count);
  bool (*dmaWaitFn)();
};
struct Ili9341Api {
  uint32_t version;
  int width;
  int height;
  bool (*begin)();
  void (*present)();
  void (*fillRect)(int x, int y, int w, int h, uint16_t color565);
  void (*beginFrame)(int x, int y, int w, int h);
  void (*pushStripRowsBE)(int w, int rows, const uint16_t* pixelsBE);
  bool (*dmaAvailable)();
  bool (*pushStripDmaAsync)(int w, int rows, const uint16_t* pixels);
  bool (*waitDma)();
  void (*endFrame)();
  void (*drawColorBars)();
  void (*drawProgressDialog)(const char* title, int percent);
  void (*drawText)(const char* text, int x, int y);
  void (*drawFps)(int fps10, int srcW, int srcH, int outW, int outH);
};
typedef const Ili9341Api* (*Ili9341GetApiFn)(const Ili9341Host* host);
