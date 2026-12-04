/* Mednafen - Multi-system Emulator
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

/*
 * Retro Plus: the PC Engine with a HuCard, taken from Beetle PCE Fast's libretro.c (the memory
 * map, the I/O page, HuCard loading with its two special cartridges, the frame and power-on) and
 * mednafen/pce_fast/input.c (the joypad port, with Mednafen's five-port multitap and one pad in
 * port 1). Left out: the CD unit, the Arcade Card, HES music files, cheats, save states, settings,
 * the 6-button pad, the mouse and the libretro frontend. ROMSpace and BaseRAM are allocated here
 * instead of being static, and BaseRAM holds the PC Engine's 8 KB (no SuperGrafx). The functions
 * at the end (pce_fast_*) are new: the interface in pce_fast.h.
 * Changes Copyright (C) 2026 Joshua Wowk, under the same license.
 */

#include <stdlib.h>
#include <string.h>

#include "pce.h"
#include "huc6280.h"
#include "vdc.h"
#include "psg.h"
#include "Blip_Buffer.h"
#include "pce_fast.h"

static const uint8 BRAM_Init_String[8] = { 'H', 'U', 'B', 'M', 0x00, 0x88, 0x10, 0x80 }; //"HUBM\x00\x88\x10\x80";

static uint8 *HuCROM = NULL;

static uint8 HuCSF2Latch = 0;

static bool IsPopulous;

static uint8 SaveRAM[2048];

bool OrderOfGriffonFix;

static PCEFast_PSG *psg = NULL;

static Blip_Buffer sbuf[2];

/* Retro Plus: allocated by pce_fast_open() (were static arrays) */
#define ROMSPACE_SIZE (0x88 * 8192 + 8192)  // + 8192 for PC-as-pointer safety padding
#define BASERAM_SIZE  (8192 + 8192)         // 8KB for PCE, + 8192 for PC-as-pointer safety padding
static uint8 *ROMSpace;
static uint8 *BaseRAM;

uint8 PCEIODataBuffer;

static DECLFR(SaveRAMRead)
{
   if((A & 8191) < 2048)
      return(SaveRAM[A & 2047]);
   return(0xFF);
}

static DECLFW(SaveRAMWrite)
{
 if((A & 8191) < 2048)
  SaveRAM[A & 2047] = V;
}

static DECLFR(HuCRead)
{
 return ROMSpace[A];
}

static DECLFW(HuCRAMWrite)
{
 ROMSpace[A] = V;
}

static DECLFR(HuCSF2Read)
{
 return(HuCROM[(A & 0x7FFFF) + 0x80000 + HuCSF2Latch * 0x80000 ]); // | (HuCSF2Latch << 19) ]);
}

static DECLFW(HuCSF2Write)
{
 if((A & 0x1FFC) == 0x1FF0)
 {
  HuCSF2Latch = (A & 0x3);
 }
}


static DECLFR(PCEBusRead)
{
 return(0xFF);
}

static DECLFW(PCENullWrite)
{
}

static DECLFR(BaseRAMRead)
{
 return BaseRAM[(size_t)A - (0xF8 * 8192)];
}

static DECLFR(BaseRAMRead_Mirrored)
{
 return(BaseRAM[A & 0x1FFF]);
}

static DECLFW(BaseRAMWrite)
{
 BaseRAM[(size_t)A - (0xF8 * 8192)] = V;
}

static DECLFW(BaseRAMWrite_Mirrored)
{
 BaseRAM[A & 0x1FFF] = V;
}

/* ---- The joypad port (from input.c): a multitap with the one pad in its first port ---- */

static uint8 pad_data;      /* Retro Plus: pce_jp_data[0]; I, II, Select, Run, Up, Right, Down, Left */
static uint8 sel;
static uint8 read_index = 0;

static uint8 INPUT_Read(unsigned int A)
{
   uint8 ret = 0xF;
   int tmp_ri = read_index;

   (void)A;
   if(tmp_ri > 0)           /* Retro Plus: ports 2 to 5 of the multitap are empty */
      ret ^= 0xF;
   else
   {
      if(sel & 1)
         ret ^= (pad_data >> 4) & 0x0F;
      else
         ret ^= pad_data & 0x0F;
   }

   ret |= 0x80; // Set when CDROM is not attached

   ret |= 0x30; // Always-set?

   return ret;
}

static void INPUT_Write(unsigned int A, uint8 V)
{
   (void)A;
   if((V & 1) && !(sel & 2) && (V & 2))
      read_index = 0;
   else if((V & 1) && !(sel & 1))
   {
      if(read_index < 255)
         read_index++;
   }
   sel = V & 3;
}

/* ---- The I/O page ---- */

#if defined(__GNUC__) || defined(__clang__) || defined(__ICC) || defined(__INTEL_COMPILER)
 #define PCEF_CASEL(label, caseval) label
#else
 #define PCEF_CASEL(label, caseval) case (caseval)
#endif

static DECLFR(IORead)
{
#if defined(__GNUC__) || defined(__clang__) || defined(__ICC) || defined(__INTEL_COMPILER)
   static const void * const IOReadHandlers[0x20] =     /* Retro Plus: static */
   {
      &&VDC_00, &&VDC_01, &&VDC_02, &&VDC_03,
      &&VCE_00, &&VCE_01, &&VCE_02, &&VCE_03,
      &&PSG_00, &&PSG_01, &&PSG_02, &&PSG_03,
      &&TIMER_00, &&TIMER_01, &&TIMER_02, &&TIMER_03,
      &&INPUT_00, &&INPUT_01, &&INPUT_02, &&INPUT_03,
      &&IRQ_00, &&IRQ_01, &&IRQ_02, &&IRQ_03,
      &&CDROM_00, &&CDROM_01, &&CDROM_02, &&CDROM_03,
      &&EXP_00, &&EXP_01, &&EXP_02, &&EXP_03
   };

   A &= 0x1FFF;

   goto *IOReadHandlers[((A & 0x1C00) >> 8) | (A & 0x3)];
#else
   A &= 0x1FFF;

   switch(((A & 0x1C00) >> 8) | (A & 0x3))
#endif
   {
      PCEF_CASEL(VDC_00, 0x00):
         HuC6280_StealCycle();
         return(VDC_Read(0));

      PCEF_CASEL(VDC_01, 0x01):
         HuC6280_StealCycle();
         return(VDC_Read(1));

      PCEF_CASEL(VDC_02, 0x02):
         HuC6280_StealCycle();
         return(VDC_Read(2));

      PCEF_CASEL(VDC_03, 0x03):
         HuC6280_StealCycle();
         return(VDC_Read(3));

      PCEF_CASEL(VCE_00, 0x04):
      PCEF_CASEL(VCE_01, 0x05):
      PCEF_CASEL(VCE_02, 0x06):
      PCEF_CASEL(VCE_03, 0x07):
      HuC6280_StealCycle();
         return(VCE_Read(A));

      PCEF_CASEL(PSG_00, 0x08):
      PCEF_CASEL(PSG_01, 0x09):
      PCEF_CASEL(PSG_02, 0x0A):
      PCEF_CASEL(PSG_03, 0x0B):
         if(HuCPU.in_block_move)
            return(0);
         return(PCEIODataBuffer);

      PCEF_CASEL(TIMER_00, 0x0C):
      PCEF_CASEL(TIMER_01, 0x0D):
      PCEF_CASEL(TIMER_02, 0x0E):
      PCEF_CASEL(TIMER_03, 0x0F):
         if(HuCPU.in_block_move)
            return(0);
      {
         uint8 ret       = HuC6280_TimerRead(A);
         PCEIODataBuffer = ret;
         return(ret);
      }

      PCEF_CASEL(INPUT_00, 0x10):
      PCEF_CASEL(INPUT_01, 0x11):
      PCEF_CASEL(INPUT_02, 0x12):
      PCEF_CASEL(INPUT_03, 0x13):
         if(HuCPU.in_block_move)
            return(0);
      {
         uint8 ret = INPUT_Read(A);
         PCEIODataBuffer = ret;
         return(ret);
      }

      PCEF_CASEL(IRQ_00, 0x14):
      PCEF_CASEL(IRQ_01, 0x15):
      PCEF_CASEL(IRQ_02, 0x16):
      PCEF_CASEL(IRQ_03, 0x17):
         if(HuCPU.in_block_move)
            return(0);
      {
         uint8 ret = HuC6280_IRQStatusRead(A);
         PCEIODataBuffer = ret;
         return(ret);
      }

      PCEF_CASEL(CDROM_00, 0x18):
      PCEF_CASEL(CDROM_01, 0x19):
      PCEF_CASEL(CDROM_02, 0x1A):
      PCEF_CASEL(CDROM_03, 0x1B):
         return(0xFF);      /* Retro Plus: no CD unit */

      PCEF_CASEL(EXP_00, 0x1C):
      PCEF_CASEL(EXP_01, 0x1D):
      PCEF_CASEL(EXP_02, 0x1E):
      PCEF_CASEL(EXP_03, 0x1F):
      return(0xFF);
   }
#if !(defined(__GNUC__) || defined(__clang__) || defined(__ICC) || defined(__INTEL_COMPILER))
   return(0xFF);
#endif
}

static DECLFW(IOWrite)
{
   A &= 0x1FFF;

   switch(A >> 10)
   {
      case 0:
         HuC6280_StealCycle();
         VDC_Write(A, V);
         break;
      case 1:
         HuC6280_StealCycle();
         VCE_Write(A, V);
         break;
      case 2:
         PCEIODataBuffer = V;
         PCEFast_PSG_Write(psg, HuCPU.timestamp / pce_overclocked, A, V);
         break;
      case 3:
         PCEIODataBuffer = V;
         HuC6280_TimerWrite(A, V);
         break;
      case 4:
         PCEIODataBuffer = V;
         INPUT_Write(A, V);
         break;
      case 5:
         PCEIODataBuffer = V;
         HuC6280_IRQStatusWrite(A, V);
         break;
      case 6:
         break;     /* Retro Plus: no CD unit */

      case 7:
         break;	// Expansion.
   }
}

/* ---- HuCard loading ---- */

static int HuCLoad(const uint8 *data, uint32 len, uint32 crc32)
{
   int x;
   uint32 sf2_threshold     = 2048 * 1024;
   uint32 sf2_required_size = 2048 * 1024 + 512 * 1024;
   uint32 m_len             = (len + 8191)&~8191;
   bool sf2_mapper          = false;

   (void)crc32;
   if(m_len >= sf2_threshold)
   {
      sf2_mapper              = true;

      if(m_len != sf2_required_size)
         m_len = sf2_required_size;
   }

   IsPopulous = 0;

   if(!(HuCROM = (uint8 *)malloc(m_len)))
      return(0);

   memset(HuCROM, 0xFF, m_len);
   memcpy(HuCROM, data, (m_len < len) ? m_len : len);

   memset(ROMSpace, 0xFF, ROMSPACE_SIZE);

   if(m_len == 0x60000)
   {
      memcpy(ROMSpace + 0x00 * 8192, HuCROM, 0x20 * 8192);
      memcpy(ROMSpace + 0x20 * 8192, HuCROM, 0x20 * 8192);
      memcpy(ROMSpace + 0x40 * 8192, HuCROM + 0x20 * 8192, 0x10 * 8192);
      memcpy(ROMSpace + 0x50 * 8192, HuCROM + 0x20 * 8192, 0x10 * 8192);
      memcpy(ROMSpace + 0x60 * 8192, HuCROM + 0x20 * 8192, 0x10 * 8192);
      memcpy(ROMSpace + 0x70 * 8192, HuCROM + 0x20 * 8192, 0x10 * 8192);
   }
   else if(m_len == 0x80000)
   {
      memcpy(ROMSpace + 0x00 * 8192, HuCROM, 0x40 * 8192);
      memcpy(ROMSpace + 0x40 * 8192, HuCROM + 0x20 * 8192, 0x20 * 8192);
      memcpy(ROMSpace + 0x60 * 8192, HuCROM + 0x20 * 8192, 0x20 * 8192);
   }
   else
   {
      memcpy(ROMSpace + 0x00 * 8192, HuCROM, (m_len < 1024 * 1024) ? m_len : 1024 * 1024);
   }

   for(x = 0x00; x < 0x80; x++)
   {
      HuCPU.FastMap[x] = &ROMSpace[x * 8192];
      HuCPU.PCERead[x] = HuCRead;
   }

   /* m_len always rounds up to a minimum of 8192, which exceeds the read
    * window (0x1F26 + 8), so this is in bounds for any non-empty ROM; the
    * explicit length check makes that safety independent of the rounding. */
   if(m_len >= (0x1F26 + 8) &&
      !memcmp(HuCROM + 0x1F26, "POPULOUS", strlen("POPULOUS")))
   {
      uint8 *PopRAM = ROMSpace + 0x40 * 8192;

      memset(PopRAM, 0xFF, 32768);

      IsPopulous = 1;

      for(x = 0x40; x < 0x44; x++)
      {
         HuCPU.FastMap[x] = &PopRAM[(x & 3) * 8192];
         HuCPU.PCERead[x] = HuCRead;
         HuCPU.PCEWrite[x] = HuCRAMWrite;
      }
   }
   else
   {
      memset(SaveRAM, 0x00, 2048);
      memcpy(SaveRAM, BRAM_Init_String, 8);    // So users don't have to manually intialize the file cabinet
      // in the CD BIOS screen.
      HuCPU.PCEWrite[0xF7] = SaveRAMWrite;
      HuCPU.PCERead[0xF7] = SaveRAMRead;
   }

   // 0x1A558
   //if(len >= 0x20000 && !memcmp(HuCROM + 0x1A558, "STREET FIGHTER#", strlen("STREET FIGHTER#")))
   /* Street Fighter 2 Mapper */
   if(sf2_mapper)
   {
      for(x = 0x40; x < 0x80; x++)
         HuCPU.PCERead[x] = HuCSF2Read;
      HuCPU.PCEWrite[0] = HuCSF2Write;
      HuCSF2Latch = 0;
   }

   return(1);
}

void PCE_Power(void)
{
 memset(BaseRAM, 0x00, 8192);
 memset(BaseRAM + 8192, 0xFF, BASERAM_SIZE - 8192);   /* Retro Plus: the padding, as the SuperGrafx RAM was */

 PCEIODataBuffer = 0xFF;

 HuC6280_Power();
 VDC_Power();
 PCEFast_PSG_Power(psg, HuCPU.timestamp / pce_overclocked);
 HuCSF2Latch = 0;     /* Retro Plus: HuC_Power() cleared only CD RAM */
}

/* ---- Retro Plus: the interface in pce_fast.h ---- */

bool pce_fast_open(const uint8_t *rom, uint32_t size, uint32_t crc, int sample_rate)
{
   int x, y;
   uint32 headerlen = 0;

   pce_fast_close();

   if(size & 0x200) // 512 byte header!
      headerlen = 512;
   if(size <= headerlen)
      return false;
   size -= headerlen;
   if(size > 4096 * 1024)
      size = 4096 * 1024;

   ROMSpace = (uint8 *)malloc(ROMSPACE_SIZE);
   BaseRAM = (uint8 *)malloc(BASERAM_SIZE);
   if(!ROMSpace || !BaseRAM)
   {
      pce_fast_close();
      return false;
   }

   /* LoadCommonPre() */
   HuC6280_Init();
   for(x = 0; x < 0x100; x++)
   {
      HuCPU.PCERead[x] = PCEBusRead;
      HuCPU.PCEWrite[x] = PCENullWrite;
   }

   OrderOfGriffonFix = (crc == 0xfae0fc60);
   if(!HuCLoad(rom + headerlen, size, crc))
   {
      pce_fast_close();
      return false;
   }

   /* LoadCommon() */
   VDC_Init();
   if(!vdc)
   {
      pce_fast_close();
      return false;
   }

   HuCPU.PCERead[0xF8] = BaseRAMRead;
   HuCPU.PCERead[0xF9] = HuCPU.PCERead[0xFA] = HuCPU.PCERead[0xFB] = BaseRAMRead_Mirrored;

   HuCPU.PCEWrite[0xF8] = BaseRAMWrite;
   HuCPU.PCEWrite[0xF9] = HuCPU.PCEWrite[0xFA] = HuCPU.PCEWrite[0xFB] = BaseRAMWrite_Mirrored;

   for(x = 0xf8; x < 0xfb; x++)
      HuCPU.FastMap[x] = &BaseRAM[0];

   HuCPU.PCERead[0xFF] = IORead;
   HuCPU.PCEWrite[0xFF] = IOWrite;

   for(y = 0; y < 2; y++)
   {
      Blip_Buffer_init(&sbuf[y]);
      if(Blip_Buffer_set_sample_rate(&sbuf[y], sample_rate, 50))
      {
         pce_fast_close();
         return false;
      }
      Blip_Buffer_set_clock_rate(&sbuf[y], (long)(PCE_MASTER_CLOCK / 3));
      Blip_Buffer_bass_freq(&sbuf[y], 10);
   }

   psg = PCEFast_PSG_new(&sbuf[0], &sbuf[1]);
   if(!psg)
   {
      pce_fast_close();
      return false;
   }
   PCEFast_PSG_SetVolume(psg, 1.0);

   pad_data = 0;
   sel = 0;
   read_index = 0;

   VDC_SetPixelFormat(NULL, 0);
   PCE_Power();
   return true;
}

int pce_fast_run_frame(uint8_t pad, bool draw, uint16_t *pixels, int *width, int16_t *stereo,
                       int max_frames)
{
   MDFN_Surface surface;
   MDFN_Rect rect;
   long n = 0;
   int y;

   if(!psg)
      return 0;

   pad_data = pad;     /* INPUT_Frame() */

   surface.pixels = pixels;
   surface.pitch = PCE_FAST_PITCH;
   memset(&rect, 0, sizeof(rect));
   VDC_RunFrame(&surface, &rect, !draw);
   if(draw && width)
      *width = rect.w;

   PCEFast_PSG_EndFrame(psg, HuCPU.timestamp / pce_overclocked);

   for(y = 0; y < 2; y++)
   {
      Blip_Buffer_end_frame(&sbuf[y], HuCPU.timestamp / pce_overclocked);
      n = Blip_Buffer_read_samples(&sbuf[y], stereo + y, max_frames);
   }

   HuC6280_ResetTS();
   return (int)n;
}

float pce_fast_fps(void)
{
   /* 455 CPU cycles a line, at the master clock / 3 */
   return (float)(PCE_MASTER_CLOCK / 3 / 455 / (vce.lc263 ? 263 : 262));
}

void pce_fast_power(void)
{
   if(psg)
      PCE_Power();
}

uint8_t *pce_fast_save_ram(uint32_t *size)
{
   if(IsPopulous)
   {
      *size = 32768;
      return ROMSpace + 0x40 * 8192;
   }
   *size = sizeof(SaveRAM);
   return SaveRAM;
}

bool pce_fast_save_used(void)
{
   int x;

   if(IsPopulous)
      return true;
   if(memcmp(SaveRAM, BRAM_Init_String, 8)) // HUBM string is modified/missing (IsBRAMUsed())
      return true;
   for(x = 8; x < 2048; x++)
      if(SaveRAM[x])
         return true;
   return false;
}

void pce_fast_close(void)
{
   int y;

   if(psg)
      PCEFast_PSG_free(psg);
   psg = NULL;
   for(y = 0; y < 2; y++)
   {
      Blip_Buffer_deinit(&sbuf[y]);
      memset(&sbuf[y], 0, sizeof(sbuf[y]));
   }
   VDC_Close();
   free(HuCROM);
   HuCROM = NULL;
   free(ROMSpace);
   ROMSpace = NULL;
   free(BaseRAM);
   BaseRAM = NULL;
   IsPopulous = false;
   OrderOfGriffonFix = false;
}
