#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

#include "MP4DEC.h"
#include "ILI9341.h"

#define MP4_MOUNTPT_SDCARD   "/mnt/sd0/BIN"
#define MP4_MOUNTPT_SPIFLASH "/mnt/spif/BIN"

#define _FILEELEM(elem) { \
  .name = #elem, \
  .addr = elem##_start, \
  .size = &elem##_size, \
}

struct fileinfo_s {
  const char *name;
  const unsigned char *addr;
  const size_t *size;
};

struct fileinfo_s mp4list[] =
{

  _FILEELEM(MP4DEC),
  _FILEELEM(ILI9341),
};

void setup()
{
  unsigned int i;
  int ret;
  FILE *fp;
  char dirpath[64] = {0};
  char filepath[64] = {0};
  enum {INTO_SD, INTO_FLASH} where;

  Serial.begin(115200);
  while (!Serial) {
    ;
  }

  Serial.println("mp4_dec_installer ver98");
  Serial.println("Select where to install MP4DEC and ILI9341?");
  Serial.println(" [1]: SD Card (Insert SD Card on the extension board)");
  Serial.println(" [2]: SPI-Flash");

  int c;
  while (true) {
    Serial.println("");
    Serial.print("Please input number. [1-2] ? ");
    while (!Serial.available());
    c = Serial.read();
    while (Serial.available()) {
      Serial.read();
    }

    if (c == '1') {
      Serial.println("1 -> SD Card");
      where = INTO_SD;
      break;
    } else if (c == '2') {
      Serial.println("2 -> SPI-Flash");
      where = INTO_FLASH;
      break;
    } else {
      if ((c != '\n') && (c != '\r'))
        Serial.write(c);
    }
  }

  if (where == INTO_SD) {
    struct stat buf;

    strncpy(dirpath, MP4_MOUNTPT_SDCARD, sizeof(dirpath));
    for (;;) {
      ret = stat("/mnt/sd0", &buf);
      if (ret) {
        Serial.println("Please insert formatted SD Card.");
        sleep(1);
      } else {
        break;
      }
    }
  } else if (where == INTO_FLASH) {
    strncpy(dirpath, MP4_MOUNTPT_SPIFLASH, sizeof(dirpath));
  }

  mkdir(dirpath, 0777);

  for (i = 0; i < sizeof(mp4list) / sizeof(mp4list[0]); i++)
    {
      snprintf(filepath, sizeof(filepath), "%s/%s",
               dirpath, mp4list[i].name);

      Serial.print("Install: ");
      Serial.print(filepath);

      unlink(filepath);

      fp = fopen(filepath, "wb");
      if (!fp) {
        Serial.printf(" Fail fopen errno=%d\n", errno);
        continue;
      }
      ret = fwrite(mp4list[i].addr, 1, *mp4list[i].size, fp);
      int closeRet = fclose(fp);
      if (ret != (int)*mp4list[i].size || closeRet != 0) {
        Serial.printf(" Fail write=%d/%u close=%d errno=%d\n",
                      ret, (unsigned)*mp4list[i].size, closeRet, errno);
        continue;
      }

      struct stat st;
      unsigned char magic[4] = {0};
      fp = fopen(filepath, "rb");
      bool verify = fp && stat(filepath, &st) == 0 &&
                    st.st_size == (off_t)*mp4list[i].size &&
                    fread(magic, 1, 4, fp) == 4 &&
                    magic[0] == 0x7f && magic[1] == 'E' &&
                    magic[2] == 'L' && magic[3] == 'F';
      if (fp) fclose(fp);
      Serial.printf(" Done. verify=%s size=%u\n",
                    verify ? "OK" : "FAIL", (unsigned)*mp4list[i].size);
    }

  Serial.println("Finished.");
}

void loop()
{

}
