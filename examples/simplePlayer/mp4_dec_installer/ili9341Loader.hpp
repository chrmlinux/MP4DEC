#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include "ili9341Abi.hpp"

struct Ili9341Loaded {
  uint8_t* base = nullptr;
  const Ili9341Api* api = nullptr;
  char path[32] = {0};
  uint32_t relocCount = 0;
  uint32_t initCount = 0;
  uint32_t version = 0;
  char error[256] = {0};
};

static inline uint32_t ili9341Rd32(const uint8_t* p) {
  uint32_t v; memcpy(&v, p, 4); return v;
}
static inline uint16_t ili9341Rd16(const uint8_t* p) {
  uint16_t v; memcpy(&v, p, 2); return v;
}
static bool ili9341RdAt(FILE* fp, uint32_t off, void* dst, uint32_t len) {
  if (fseek(fp, (long)off, SEEK_SET)) return false;
  return fread(dst, 1, len, fp) == len;
}

static bool ili9341NameEq(FILE* fp, uint32_t strOff, uint32_t nameOff,
                   const char* want) {
  char buf[24];
  if (!ili9341RdAt(fp, strOff + nameOff, buf, sizeof(buf) - 1)) return false;
  buf[sizeof(buf) - 1] = 0;
  return !strcmp(buf, want);
}

static bool ili9341Load(const char* path, const Ili9341Host* host,
                       Ili9341Loaded* out) {
  *out = Ili9341Loaded();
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
  uint32_t phoff = ili9341Rd32(eh + 28), shoff = ili9341Rd32(eh + 32);
  uint16_t phentsize = ili9341Rd16(eh + 42), phnum = ili9341Rd16(eh + 44);
  uint16_t shentsize = ili9341Rd16(eh + 46), shnum = ili9341Rd16(eh + 48);
  uint16_t shstrndx = ili9341Rd16(eh + 50);
  if (phentsize < 32 || shentsize < 40 || phnum > 16 || shnum > 64) {
    fclose(fp); return false;
  }

  uint32_t lo = 0xFFFFFFFFu, hi = 0;
  for (int i = 0; i < phnum; i++) {
    uint8_t ph[32];
    if (!ili9341RdAt(fp, phoff + i * phentsize, ph, sizeof(ph))) {
      fclose(fp); return false;
    }
    if (ili9341Rd32(ph) != 1) continue;
    uint32_t va = ili9341Rd32(ph + 8), memsz = ili9341Rd32(ph + 20);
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
    if (!ili9341RdAt(fp, phoff + i * phentsize, ph, sizeof(ph))) goto fail;
    if (ili9341Rd32(ph) != 1) continue;
    uint32_t off = ili9341Rd32(ph + 4), va = ili9341Rd32(ph + 8), filesz = ili9341Rd32(ph + 16);
    if (va < lo || va + filesz > hi) goto fail;
    if (filesz && !ili9341RdAt(fp, off, img + (va - lo), filesz)) goto fail;
  }
  {

    uint32_t shstrOff = 0;
    if (shstrndx < shnum) {
      uint8_t sh[40];
      if (!ili9341RdAt(fp, shoff + shstrndx * shentsize, sh, sizeof(sh))) goto fail;
      shstrOff = ili9341Rd32(sh + 16);
    }
    uint32_t dynsymOff = 0, dynsymSize = 0, dynstrOff = 0;

    uint32_t relOffs[8], relSizes[8];
    int relSecs = 0;
    uint32_t initAddr = 0, initSize = 0;
    uint32_t gotAddr = 0, gotSize = 0;
    for (int i = 0; i < shnum && shstrOff; i++) {
      uint8_t sh[40];
      if (!ili9341RdAt(fp, shoff + i * shentsize, sh, sizeof(sh))) goto fail;
      uint32_t nameOff = ili9341Rd32(sh), type = ili9341Rd32(sh + 4);
      uint32_t addr = ili9341Rd32(sh + 12), off = ili9341Rd32(sh + 16), size = ili9341Rd32(sh + 20);
      if (ili9341NameEq(fp, shstrOff, nameOff, ".dynsym")) {
        dynsymOff = off; dynsymSize = size;
      } else if (ili9341NameEq(fp, shstrOff, nameOff, ".dynstr")) {
        dynstrOff = off;
      } else if (type == 9   && relSecs < 8) {
        relOffs[relSecs] = off; relSizes[relSecs] = size; relSecs++;
      } else if (ili9341NameEq(fp, shstrOff, nameOff, ".init_array")) {
        initAddr = addr; initSize = size;
      } else if (ili9341NameEq(fp, shstrOff, nameOff, ".got")) {
        gotAddr = addr; gotSize = size;
      }
    }
    if (!dynsymOff || !dynstrOff || !relSecs) goto fail;
    int32_t bias = (int32_t)((uintptr_t)img - lo);
    uint32_t relocCount = 0;
    for (int rs = 0; rs < relSecs; rs++)
    for (uint32_t i = 0; i + 8 <= relSizes[rs]; i += 8) {
      uint8_t rel[8];
      if (!ili9341RdAt(fp, relOffs[rs] + i, rel, sizeof(rel))) goto fail;
      uint32_t off = ili9341Rd32(rel), info = ili9341Rd32(rel + 4);
      uint32_t type = info & 0xFF, sym = info >> 8;
      if (off < lo || off + 4 > hi) goto fail;
      uint32_t* p = (uint32_t*)(img + (off - lo));
      uint32_t symVal = 0;
      if (sym && sym * 16 + 16 <= dynsymSize) {
        uint8_t ds[16];
        if (!ili9341RdAt(fp, dynsymOff + sym * 16, ds, sizeof(ds))) goto fail;
        symVal = ili9341Rd32(ds + 4);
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
    Ili9341GetApiFn entry = nullptr;
    for (uint32_t i = 0; i + 16 <= dynsymSize; i += 16) {
      uint8_t ds[16];
      if (!ili9341RdAt(fp, dynsymOff + i, ds, sizeof(ds))) goto fail;
      if (ili9341NameEq(fp, dynstrOff, ili9341Rd32(ds), "ili9341GetApi")) {
        entry = (Ili9341GetApiFn)(uintptr_t)(ili9341Rd32(ds + 4) + bias);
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

static bool ili9341LoadAny(const Ili9341Host* host, Ili9341Loaded* out) {
  Ili9341Loaded first;
  if (ili9341Load("/mnt/spif/BIN/ILI9341", host, &first) &&
      first.version >= 1) { *out = first; return true; }
  char firstErr[160];
  if (first.api)
    snprintf(firstErr, sizeof(firstErr), "%s old ABI v%u",
             first.path, (unsigned)first.version);
  else
    snprintf(firstErr, sizeof(firstErr), "%s", first.error);
  if (first.base) free(first.base);
  if (ili9341Load("/mnt/sd0/BIN/ILI9341", host, out) &&
      out->version >= 1) return true;
  char secondErr[160];
  if (out->api)
    snprintf(secondErr, sizeof(secondErr), "%s old ABI v%u",
             out->path, (unsigned)out->version);
  else
    snprintf(secondErr, sizeof(secondErr), "%s", out->error);
  if (out->base) { free(out->base); out->base = nullptr; out->api = nullptr; }
  snprintf(out->error, sizeof(out->error), "%s; %s", firstErr, secondErr);
  return false;
}
