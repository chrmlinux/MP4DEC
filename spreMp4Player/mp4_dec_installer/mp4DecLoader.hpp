#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include "mp4DecAbi.hpp"

struct Mp4DecLoaded {
  uint8_t* base = nullptr;
  const Mp4DecApi* api = nullptr;
  char path[32] = {0};
  uint32_t relocCount = 0;
  uint32_t initCount = 0;
  uint32_t version = 0;
  char error[256] = {0};
};

static inline uint32_t rd32(const uint8_t* p) {
  uint32_t v; memcpy(&v, p, 4); return v;
}
static inline uint16_t rd16(const uint8_t* p) {
  uint16_t v; memcpy(&v, p, 2); return v;
}
static bool rdAt(FILE* fp, uint32_t off, void* dst, uint32_t len) {
  if (fseek(fp, (long)off, SEEK_SET)) return false;
  return fread(dst, 1, len, fp) == len;
}

static bool nameEq(FILE* fp, uint32_t strOff, uint32_t nameOff,
                   const char* want) {
  char buf[24];
  if (!rdAt(fp, strOff + nameOff, buf, sizeof(buf) - 1)) return false;
  buf[sizeof(buf) - 1] = 0;
  return !strcmp(buf, want);
}

static bool mp4DecLoad(const char* path, const Mp4DecHost* host,
                       Mp4DecLoaded* out) {
  *out = Mp4DecLoaded();
  snprintf(out->path, sizeof(out->path), "%s", path);
  FILE* fp = fopen(path, "rb");
  if (!fp) {
    snprintf(out->error, sizeof(out->error), "%s fopen errno=%d",
             path, errno);
    return false;
  }
  uint8_t eh[52];
  bool ok = fread(eh, 1, sizeof(eh), fp) == sizeof(eh) &&
            !memcmp(eh, "\x7f" "ELF", 4) && eh[4] == 1 && eh[5] == 1;
  if (!ok) { fclose(fp); return false; }
  uint32_t phoff = rd32(eh + 28), shoff = rd32(eh + 32);
  uint16_t phentsize = rd16(eh + 42), phnum = rd16(eh + 44);
  uint16_t shentsize = rd16(eh + 46), shnum = rd16(eh + 48);
  uint16_t shstrndx = rd16(eh + 50);
  if (phentsize < 32 || shentsize < 40 || phnum > 16 || shnum > 64) {
    fclose(fp); return false;
  }

  uint32_t lo = 0xFFFFFFFFu, hi = 0;
  for (int i = 0; i < phnum; i++) {
    uint8_t ph[32];
    if (!rdAt(fp, phoff + i * phentsize, ph, sizeof(ph))) {
      fclose(fp); return false;
    }
    if (rd32(ph) != 1) continue;
    uint32_t va = rd32(ph + 8), memsz = rd32(ph + 20);
    if (va < lo) lo = va;
    if (va + memsz > hi) hi = va + memsz;
  }
  if (lo == 0xFFFFFFFFu || hi <= lo || hi - lo > 512 * 1024) {
    fclose(fp); return false;
  }
  uint8_t* base = (uint8_t*)malloc(hi - lo + 16);
  if (!base) { fclose(fp); return false; }
  uintptr_t aligned = ((uintptr_t)base + 15) & ~(uintptr_t)15;
  uint8_t* img = (uint8_t*)aligned;
  memset(img, 0, hi - lo);

  for (int i = 0; i < phnum; i++) {
    uint8_t ph[32];
    if (!rdAt(fp, phoff + i * phentsize, ph, sizeof(ph))) goto fail;
    if (rd32(ph) != 1) continue;
    uint32_t off = rd32(ph + 4), va = rd32(ph + 8), filesz = rd32(ph + 16);
    if (va < lo || va + filesz > hi) goto fail;
    if (filesz && !rdAt(fp, off, img + (va - lo), filesz)) goto fail;
  }
  {

    uint32_t shstrOff = 0;
    if (shstrndx < shnum) {
      uint8_t sh[40];
      if (!rdAt(fp, shoff + shstrndx * shentsize, sh, sizeof(sh))) goto fail;
      shstrOff = rd32(sh + 16);
    }
    uint32_t dynsymOff = 0, dynsymSize = 0, dynstrOff = 0;

    uint32_t relOffs[8], relSizes[8];
    int relSecs = 0;
    uint32_t initAddr = 0, initSize = 0;
    uint32_t gotAddr = 0, gotSize = 0;
    for (int i = 0; i < shnum && shstrOff; i++) {
      uint8_t sh[40];
      if (!rdAt(fp, shoff + i * shentsize, sh, sizeof(sh))) goto fail;
      uint32_t nameOff = rd32(sh), type = rd32(sh + 4);
      uint32_t addr = rd32(sh + 12), off = rd32(sh + 16), size = rd32(sh + 20);
      if (nameEq(fp, shstrOff, nameOff, ".dynsym")) {
        dynsymOff = off; dynsymSize = size;
      } else if (nameEq(fp, shstrOff, nameOff, ".dynstr")) {
        dynstrOff = off;
      } else if (type == 9   && relSecs < 8) {
        relOffs[relSecs] = off; relSizes[relSecs] = size; relSecs++;
      } else if (nameEq(fp, shstrOff, nameOff, ".init_array")) {
        initAddr = addr; initSize = size;
      } else if (nameEq(fp, shstrOff, nameOff, ".got")) {
        gotAddr = addr; gotSize = size;
      }
    }
    if (!dynsymOff || !dynstrOff || !relSecs) goto fail;
    int32_t bias = (int32_t)((uintptr_t)img - lo);
    uint32_t relocCount = 0;
    for (int rs = 0; rs < relSecs; rs++)
    for (uint32_t i = 0; i + 8 <= relSizes[rs]; i += 8) {
      uint8_t rel[8];
      if (!rdAt(fp, relOffs[rs] + i, rel, sizeof(rel))) goto fail;
      uint32_t off = rd32(rel), info = rd32(rel + 4);
      uint32_t type = info & 0xFF, sym = info >> 8;
      if (off < lo || off + 4 > hi) goto fail;
      uint32_t* p = (uint32_t*)(img + (off - lo));
      uint32_t symVal = 0;
      if (sym && sym * 16 + 16 <= dynsymSize) {
        uint8_t ds[16];
        if (!rdAt(fp, dynsymOff + sym * 16, ds, sizeof(ds))) goto fail;
        symVal = rd32(ds + 4);
      }
      if (type == 23) {
        *p += bias;
      } else if (type == 21 || type == 22) {
        *p = symVal + bias;
      } else if (type == 2) {
        *p += symVal + bias;
      } else goto fail;
      relocCount++;
    }

    if (gotAddr >= lo && gotSize >= 4 && gotAddr + 4 <= hi)
      *(uint32_t*)(img + (gotAddr - lo)) += bias;
    Mp4DecGetApiFn entry = nullptr;
    for (uint32_t i = 0; i + 16 <= dynsymSize; i += 16) {
      uint8_t ds[16];
      if (!rdAt(fp, dynsymOff + i, ds, sizeof(ds))) goto fail;
      if (nameEq(fp, dynstrOff, rd32(ds), "mp4DecGetApi")) {
        entry = (Mp4DecGetApiFn)(uintptr_t)(rd32(ds + 4) + bias);
        break;
      }
    }
    fclose(fp);
    if (!entry) { free(base); return false; }
#if defined(__arm__)
    __asm volatile("dsb\nisb" ::: "memory");
#endif
    out->base = base;
    snprintf(out->path, sizeof(out->path), "%s", path);
    out->relocCount = relocCount;
    out->api = entry(host);
    if (!out->api || out->api->version < 1) {
      snprintf(out->error, sizeof(out->error), "%s bad api", path);
      free(base); out->base = nullptr; out->api = nullptr;
      return false;
    }
    out->version = out->api->version;

    if (initAddr >= lo && initAddr + initSize <= hi) {
      for (uint32_t i = 0; i + 4 <= initSize; i += 4) {
        uint32_t fn = *(uint32_t*)(img + (initAddr - lo) + i);
        if (!fn || fn == 0xFFFFFFFFu) continue;
        if (fn < (uint32_t)(uintptr_t)img ||
            fn >= (uint32_t)(uintptr_t)(img + (hi - lo)) || !(fn & 1)) {
          snprintf(out->error, sizeof(out->error), "%s bad init_array", path);
          free(base); out->base = nullptr; out->api = nullptr;
          return false;
        }
        ((void (*)(void))(uintptr_t)fn)();
        out->initCount++;
      }
    }
#if defined(__arm__)
    __asm volatile("dsb\nisb" ::: "memory");
#endif
    return true;
  }
fail:
  if (!out->error[0])
    snprintf(out->error, sizeof(out->error),
             "%s bad ELF/reloc (size or format)", path);
  fclose(fp);
  free(base);
  out->base = nullptr; out->api = nullptr;
  return false;
}

static bool mp4DecLoadAny(const Mp4DecHost* host, Mp4DecLoaded* out) {
  Mp4DecLoaded first;
  if (mp4DecLoad("/mnt/spif/BIN/MP4DEC", host, &first) &&
      first.version >= 4) { *out = first; return true; }
  char firstErr[160];
  if (first.api)
    snprintf(firstErr, sizeof(firstErr),
             "%s old ABI v%u (need v4, run mp4_dec_installer)",
             first.path, (unsigned)first.version);
  else
    snprintf(firstErr, sizeof(firstErr), "%s", first.error);
  if (first.base) free(first.base);
  if (mp4DecLoad("/mnt/sd0/BIN/MP4DEC", host, out) &&
      out->version >= 4) return true;
  char secondErr[160];
  if (out->api)
    snprintf(secondErr, sizeof(secondErr),
             "%s old ABI v%u (need v4, run mp4_dec_installer)",
             out->path, (unsigned)out->version);
  else
    snprintf(secondErr, sizeof(secondErr), "%s", out->error);
  if (out->base) { free(out->base); out->base = nullptr; out->api = nullptr; }
  snprintf(out->error, sizeof(out->error), "%s; %s", firstErr, secondErr);
  return false;
}
