#include "mps_boot_flag.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int slot_from_text(const char *text, MPS_BootSlot_t *slot)
{
  if ((text == NULL) || (slot == NULL)) {
    return -1;
  }
  if ((strcmp(text, "A") == 0) || (strcmp(text, "a") == 0)) {
    *slot = MPS_BOOT_SLOT_A;
    return 0;
  }
  if ((strcmp(text, "B") == 0) || (strcmp(text, "b") == 0)) {
    *slot = MPS_BOOT_SLOT_B;
    return 0;
  }

  return -1;
}

int main(int argc, char **argv)
{
  MPS_BootFlag_t flag;
  MPS_BootSlot_t active_slot;
  FILE *out;

  if (argc != 3) {
    fprintf(stderr, "usage: %s <A|B> <output.bin>\n", argv[0]);
    return 2;
  }

  if (slot_from_text(argv[1], &active_slot) != 0) {
    fprintf(stderr, "invalid slot '%s', expected A or B\n", argv[1]);
    return 2;
  }

  memset(&flag, 0, sizeof(flag));
  flag.magic = MPS_BOOT_FLAG_MAGIC;
  flag.version = MPS_BOOT_FLAG_VERSION;
  flag.size = (uint16_t)sizeof(flag);
  flag.active_slot = active_slot;
  flag.pending_slot = MPS_BOOT_SLOT_NONE;
  flag.confirmed = 1U;
  flag.boot_count = 0U;
  flag.crc32 = MPS_BootFlag_Crc32(&flag);

  out = fopen(argv[2], "wb");
  if (out == NULL) {
    fprintf(stderr, "open %s failed: %s\n", argv[2], strerror(errno));
    return 1;
  }

  if (fwrite(&flag, 1U, sizeof(flag), out) != sizeof(flag)) {
    fprintf(stderr, "write %s failed\n", argv[2]);
    (void)fclose(out);
    return 1;
  }

  if (fclose(out) != 0) {
    fprintf(stderr, "close %s failed: %s\n", argv[2], strerror(errno));
    return 1;
  }

  printf("slot=%s crc32=0x%08lX wrote %zu bytes to %s\n",
         (active_slot == MPS_BOOT_SLOT_A) ? "A" : "B",
         (unsigned long)flag.crc32,
         sizeof(flag),
         argv[2]);
  return 0;
}
