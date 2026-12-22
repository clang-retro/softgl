/* nv.h - a fake NVIDIA card for the host tests of the DOS Glide
 * drivers glide_nv3.c and glide_nv10.c. The test of the VSA-100
 * (tests/vsa100.c) also uses it for glide_sst1.c. The fake gives the DOS
 * functions of softgl_dos.h (PCI, DPMI mappings, XMS blocks and VBE) and keeps the
 * registers and video memory in system memory. The driver writes with
 * SGL_NV_STORE; the fake records each write, so that a test can examine
 * the methods that went to the FIFO.
 *
 * Include this file before the driver. It defines __MSDOS__ and
 * __i386__, so that the driver code compiles on the host.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef SGL_FAKE_NV_H
#define SGL_FAKE_NV_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "softgl_dos.h"

#ifndef __MSDOS__
#define __MSDOS__ 1
#endif
#ifndef __i386__
#define __i386__ 1
#endif

/* The physical addresses of PCI region 0 (registers) and region 1
 * (video memory) of the fake card. */
#define FAKE_BAR0 0xE0000000ul
#define FAKE_BAR1 0xD0000000ul
#define FAKE_BAR2 0xC0000000ul /* region 2: an aperture that the fake does not map */
#define FAKE_REGS_SIZE 0x1000000ul
#define FAKE_VRAM_SIZE 0x2000000ul

/* The offset of the FIFO of channel 0 in region 0. */
#define FAKE_FIFO 0x800000ul

/* The physical address and the size of the fake system memory that
 * sgl_phys_alloc gives (region 2 of the log). */
#define FAKE_RAM 0x10000000ul
#define FAKE_RAM_SIZE 0x1000000ul

/* A recorded write: the byte offset in its region (0: registers, 1:
 * video memory) and the value. */
typedef struct {
  int region;
  uint32_t offset, value;
} fake_write;

/* The state of the fake card. */
static struct {
  uint16_t device;     /* the PCI device ID */
  uint32_t memory;     /* the video memory that VBE gives */
  uint8_t *regs, *vram; /* region 0 and region 1 */
  uint8_t *ram;         /* the fake system memory (region 2) */
  uint32_t ram_used;    /* the bytes of ram that sgl_phys_alloc gave */
  int phys_blocks;      /* the blocks that are not free */
  fake_write *log;
  size_t count, capacity;
  uint32_t ms;
  int maps, mode;
  int regs_bar, vram_bar; /* the PCI regions of the registers and of video memory */
} fake;

/* Records the write of value at addr, then writes it. */
static inline void fake_store(volatile void *addr, uint32_t value) {
  uint8_t *p = (uint8_t *)(uintptr_t)addr;
  fake_write *w;
  if (fake.count == fake.capacity) {
    fake.capacity = fake.capacity ? 2 * fake.capacity : 65536;
    fake.log = (fake_write *)realloc(fake.log, fake.capacity * sizeof *fake.log);
    if (!fake.log) abort();
  }
  w = &fake.log[fake.count++];
  if (p >= fake.regs && p < fake.regs + FAKE_REGS_SIZE) {
    w->region = 0, w->offset = (uint32_t)(p - fake.regs);
  } else if (p >= fake.vram && p < fake.vram + FAKE_VRAM_SIZE) {
    w->region = 1, w->offset = (uint32_t)(p - fake.vram);
  } else if (fake.ram && p >= fake.ram && p < fake.ram + FAKE_RAM_SIZE) {
    w->region = 2, w->offset = (uint32_t)(p - fake.ram);
  } else {
    abort();
  }
  w->value = value;
  /* The methods go to the FIFO, not to memory. */
  if (w->region == 0 && w->offset >= FAKE_FIFO) return;
  memcpy(p, &value, 4);
}

#define SGL_NV_STORE(addr, value) fake_store((addr), (value))

/* Sets a new fake card with PCI device ID device and memory bytes of
 * video memory, and clears the log. */
static inline void fake_reset(uint16_t device, uint32_t memory) {
  uint16_t free_bytes = 0x200;
  if (!fake.regs) fake.regs = (uint8_t *)malloc(FAKE_REGS_SIZE);
  if (!fake.vram) fake.vram = (uint8_t *)malloc(FAKE_VRAM_SIZE);
  if (!fake.ram) fake.ram = (uint8_t *)malloc(FAKE_RAM_SIZE);
  if (!fake.regs || !fake.vram || !fake.ram) abort();
  memset(fake.regs, 0, FAKE_REGS_SIZE);
  memset(fake.vram, 0, FAKE_VRAM_SIZE);
  memset(fake.ram, 0, FAKE_RAM_SIZE);
  fake.ram_used = 0;
  fake.phys_blocks = 0;
  /* FifoFree of subchannel 0: an empty FIFO of 512 bytes. */
  memcpy(fake.regs + FAKE_FIFO + 0x10, &free_bytes, 2);
  fake.device = device;
  fake.memory = memory;
  fake.count = 0;
  fake.maps = 0;
  fake.mode = 0;
  fake.regs_bar = 0;
  fake.vram_bar = 1;
}

/* Gives the value of the last write of method mthd to subchannel sub
 * at or after log entry from in *value. Gives 1 when there is one. */
static inline int fake_method(size_t from, int sub, uint32_t mthd, uint32_t *value) {
  uint32_t offset = (uint32_t)FAKE_FIFO + 0x2000u * (uint32_t)sub + mthd;
  size_t i;
  int found = 0;
  for (i = from; i < fake.count; i++)
    if (fake.log[i].region == 0 && fake.log[i].offset == offset) *value = fake.log[i].value, found = 1;
  return found;
}

/* Gives the number of the writes to the FIFO of subchannel sub at or
 * after log entry from. */
static inline size_t fake_fifo_writes(size_t from, int sub) {
  size_t i, n = 0;
  for (i = from; i < fake.count; i++) {
    uint32_t o = fake.log[i].offset;
    if (fake.log[i].region == 0 && o >= FAKE_FIFO + 0x2000u * (uint32_t)sub && o < FAKE_FIFO + 0x2000u * (uint32_t)(sub + 1))
      n++;
  }
  return n;
}

/* Gives the method of the n-th write to the FIFO of subchannel sub at
 * or after log entry from in *mthd, and its value in *value. Gives 1
 * when there is one. */
static inline int fake_fifo_at(size_t from, int sub, size_t n, uint32_t *mthd, uint32_t *value) {
  size_t i;
  for (i = from; i < fake.count; i++) {
    uint32_t o = fake.log[i].offset;
    if (fake.log[i].region != 0 || o < FAKE_FIFO + 0x2000u * (uint32_t)sub ||
        o >= FAKE_FIFO + 0x2000u * (uint32_t)(sub + 1))
      continue;
    if (n-- == 0) {
      *mthd = o - (uint32_t)FAKE_FIFO - 0x2000u * (uint32_t)sub;
      *value = fake.log[i].value;
      return 1;
    }
  }
  return 0;
}

/* Gives the 32-bit value at offset in region 0. */
static inline uint32_t fake_reg(uint32_t offset) {
  uint32_t v;
  memcpy(&v, fake.regs + offset, 4);
  return v;
}

/* Gives the 32-bit value at offset in region 1. */
static inline uint32_t fake_vram32(uint32_t offset) {
  uint32_t v;
  memcpy(&v, fake.vram + offset, 4);
  return v;
}

/* Gives the 16-bit value at offset in region 1. */
static inline uint16_t fake_vram16(uint32_t offset) {
  uint16_t v;
  memcpy(&v, fake.vram + offset, 2);
  return v;
}

/* Gives the float of the bits u. */
static inline float fake_float(uint32_t u) {
  float f;
  memcpy(&f, &u, sizeof f);
  return f;
}

/* The fake PCI bus has one card with the device ID of the fake (an
 * NVIDIA or an SGS-Thomson ID). */
int sgl_pci_find(const sgl_pci_id *ids, int index, sgl_pci_device *out) {
  for (; ids->vendor; ids++)
    if (ids->device == fake.device && index == 0) {
      memset(out, 0, sizeof *out);
      out->vendor = ids->vendor, out->device = fake.device;
      return 1;
    }
  return 0;
}

/* Gives the PCI command register (memory space off). */
uint16_t sgl_pci_read16(const sgl_pci_device *d, int reg) {
  (void)d, (void)reg;
  return 0;
}

/* Writes a PCI configuration register: the fake does nothing. */
void sgl_pci_write16(const sgl_pci_device *d, int reg, uint16_t value) { (void)d, (void)reg, (void)value; }

/* Gives a 32-bit PCI configuration register: 0. */
uint32_t sgl_pci_read32(const sgl_pci_device *d, int reg) {
  (void)d, (void)reg;
  return 0;
}

/* Writes a 32-bit PCI configuration register: the fake does nothing. */
void sgl_pci_write32(const sgl_pci_device *d, int reg, uint32_t value) { (void)d, (void)reg, (void)value; }

/* Gives the registers (region 0, or fake.regs_bar) or video memory
 * (region 1, or fake.vram_bar) of the fake card. Region 2 is
 * FAKE_BAR2. */
uint32_t sgl_pci_bar(const sgl_pci_device *d, int bar) {
  (void)d;
  if (bar == 2 && fake.regs_bar != 2 && fake.vram_bar != 2) return (uint32_t)FAKE_BAR2;
  return bar == fake.regs_bar ? (uint32_t)FAKE_BAR0 : bar == fake.vram_bar ? (uint32_t)FAKE_BAR1 : 0u;
}

/* Gives the system memory of a physical address of the fake card. */
volatile void *sgl_map_physical(uint32_t phys, uint32_t size) {
  fake.maps++;
  if (phys >= FAKE_BAR0 && phys - FAKE_BAR0 + size <= FAKE_REGS_SIZE) return fake.regs + (phys - FAKE_BAR0);
  if (phys >= FAKE_BAR1 && phys - FAKE_BAR1 + size <= FAKE_VRAM_SIZE) return fake.vram + (phys - FAKE_BAR1);
  if (phys >= FAKE_RAM && phys - FAKE_RAM + size <= FAKE_RAM_SIZE) return fake.ram + (phys - FAKE_RAM);
  fake.maps--;
  return NULL;
}

/* Frees a mapping of sgl_map_physical. */
void sgl_unmap_physical(volatile void *p) {
  (void)p;
  fake.maps--;
}

/* Gives a block of the fake system memory, on a 4 KB boundary. Gives 0
 * when the fake memory is full. */
int sgl_phys_alloc(uint32_t size, sgl_phys_block *out) {
  uint32_t bytes = (size + 0xFFFu) & ~0xFFFu;
  memset(out, 0, sizeof *out);
  if (bytes > FAKE_RAM_SIZE - fake.ram_used) return 0;
  out->phys = (uint32_t)FAKE_RAM + fake.ram_used;
  out->size = bytes;
  out->used = 1;
  fake.ram_used += bytes;
  fake.phys_blocks++;
  return 1;
}

/* Frees a block of sgl_phys_alloc: the fake only counts the blocks. */
void sgl_phys_free(sgl_phys_block *block) {
  if (block->used) fake.phys_blocks--;
  memset(block, 0, sizeof *block);
}

/* Gives a VBE mode of 640 x 480 or 800 x 600 with an LFB at region 1:
 * 15-bit color for the modes 110h and 113h, 16-bit color for 111h and
 * 114h. */
int sgl_vbe_mode_info(int mode, sgl_vbe_mode *out) {
  memset(out, 0, sizeof *out);
  out->attributes = 0x81;
  switch (mode) {
    case 0x110: case 0x111: out->width = 640, out->height = 480; break;
    case 0x113: case 0x114: out->width = 800, out->height = 600; break;
    default: return 0;
  }
  out->bits = (uint8_t)(mode == 0x110 || mode == 0x113 ? 15 : 16);
  out->stride = (uint16_t)(out->width * 2);
  out->lfb = (uint32_t)FAKE_BAR1;
  return 1;
}

/* Gives the video memory of the fake card. */
uint32_t sgl_vbe_memory(void) { return fake.memory; }

/* Keeps the mode. */
int sgl_vbe_set_mode(int mode, int lfb) {
  (void)lfb;
  fake.mode = mode;
  return 1;
}

/* Shows the frame buffer from line: the fake does nothing. */
int sgl_vbe_display_start(int line, int vsync) {
  (void)line, (void)vsync;
  return 1;
}

/* Sets the text mode. */
void sgl_vbe_text_mode(void) { fake.mode = 3; }

/* Gives a time that goes on by 1 ms at each call. */
uint32_t sgl_dos_ms(void) { return ++fake.ms; }

#endif
