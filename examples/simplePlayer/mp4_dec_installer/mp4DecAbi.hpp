#pragma once
#include <cstdint>
#include <cstddef>

struct Mp4DecHost {
  void* (*mallocFn)(size_t);
  void (*freeFn)(void*);
  void* (*memcpyFn)(void*, const void*, size_t);
  void* (*memsetFn)(void*, int, size_t);
  void* (*memmoveFn)(void*, const void*, size_t);
  int (*memcmpFn)(const void*, const void*, size_t);
  size_t (*strlenFn)(const char*);
  int (*vsnprintfFn)(char*, size_t, const char*, __builtin_va_list);

  bool (*readAt)(void* ctx, uint64_t pos, uint8_t* buf, uint32_t len);
  uint64_t (*fileSize)(void* ctx);

  void (*refSetSlotBytes)(void* ctx, uint32_t n);
  bool (*refWritePic)(void* ctx, int slot, const uint8_t* data, size_t n);
  bool (*refReadWindow)(void* ctx, int slot, size_t offset, uint8_t* dst,
                        size_t n);
};

struct Mp4DecInfo {
  uint32_t width, height, profile;
  uint32_t sampleCount, totalSampleCount;
  uint32_t fps100, frameIndex, decodedCount;
  uint32_t estimatedHeapBytes;
  uint32_t boxCount;
  int32_t spillNeeded;
  int32_t audioPresent, audioCodec;
  uint32_t audioRate, audioChannels, audioSampleCount;
  uint32_t audioTotalSampleCount;
  int32_t truncated;
  char codec[8];
  char error[160];
};

struct Mp4DecApi {
  uint32_t version;
  void* (*create)(void* ctx);
  void (*destroy)(void* dec);
  bool (*open)(void* dec);
  void (*info)(void* dec, Mp4DecInfo* out);

  void (*box)(void* dec, uint32_t i, char* typeOut, uint64_t* pos,
              uint64_t* size);
  bool (*decodeNext)(void* dec, int* outW, int* outH);
  void (*convertScaledRows)(void* dec, int y0, int rows, int outW, int div,
                            uint16_t* out);
  uint32_t (*audioSample)(void* dec, uint32_t i, uint8_t* buf, uint32_t cap);
  void (*freeAudioSamples)(void* dec);

  bool (*seekKeyframeAtOrBefore)(void* dec, uint32_t target);
  void (*convertScaledRowsBE)(void* dec, int y0, int rows, int outW,
                              int div, uint16_t* out);
  void (*preallocate)(void* dec);
};

typedef const Mp4DecApi* (*Mp4DecGetApiFn)(const Mp4DecHost* host);
