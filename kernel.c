/*
 *  UMDTool
 *  Copyright (C) 2026, Freakler
 *  
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *  
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 *  GNU General Public License for more details.
 *  
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <http://www.gnu.org/licenses/>.
 */
 
#include <pspsysmem_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "lib/libpspexploit.h"

//#define DEBUG

enum { // (copy from main.h)
   NOTRUN,
   START,
   PATCH,
   UNPATCH,
   INPROGRESS,
   ABORT,
   ERROR,
   DONE,
   DISC_MISMATCH
}; 

enum { 
   FALSE,
   TRUE
}; 

extern char app_path[];
extern int flag_init, flag_getinfo, flag_validate, flag_content, flag_read_pvd, flag_read_spk, flag_dump_pvd, flag_read_pfi, flag_read_mki, flag_sfo, flag_exit;
extern int dump_preservation;
extern volatile int umd_suspending, flag_dump_umd, flag_dump_pfi, flag_dump_mki;
extern volatile int flag_reset, flag_patch_spock9, disc_removed;
extern volatile unsigned int umd_resume_generation, umd_resume_request, umd_resume_done;

#ifdef DEBUG
extern char debugbuffer1[];
extern char debugbuffer2[];
extern char debugbuffer3[];
#endif

#define _ES32(val) \
   ((u32)(((((u32)val) & 0xff000000) >> 24) | \
          ((((u32)val) & 0x00ff0000) >> 8 ) | \
          ((((u32)val) & 0x0000ff00) << 8 ) | \
          ((((u32)val) & 0x000000ff) << 24)))
         
typedef struct {
   unsigned char peripheral_device_type;
   unsigned char removable;
   unsigned char standard_ver;
   unsigned char atapi_response;
   unsigned int additional;
   char vendor_id[8];    // VendorId (eg "SCEI")
   char product_id[16];  // ProductId (eg "UMD ROM DRIVE")
   char product_rev[4];  // ProductRevisionLevel
   char sony_spec[0x14]; // VendorSpecific (eg "1.240ANov10 ,2006")
} ATAPI_INQURIY;

typedef struct SceUmdDiscInfo {
   unsigned int uiSize;
   unsigned int uiMediaType;
   unsigned int uiRegionId;
} SceUmdDiscInfo;

typedef struct AtaParams {
   u32 lba;    // LOGICAL BLOCK ADDRESS (little endian)
   u32 unk;
   u16 len;    // TRANSFER LENGTH (little endian)
   u8  rdfroo; // RDPROTECT DPO FUA RARC Obsolete Obsolete
   u8  control;
} AtaParams;
  
/** Variables used in main.c (everything with "k_" prefix) **/ 

int GAME = FALSE, VIDEO = FALSE, AUDIO = FALSE, UPDATE = FALSE;

SceUmdDiscInfo k_discInfo = { 8, 0, 0 };
unsigned char k_DKI[512] = "";
unsigned char k_MKI[0x4000] = "";
unsigned char k_PFI[2064] = "";
unsigned char k_spk1[0x20] = "";
unsigned char k_spk4[0x10] = "";
unsigned char k_spk5[0x10] = "";
char k_targetpath[256] = "ms0:/ISO/";
char k_targetname[256] = "UMD9660";
char k_target[1024] = "";
char k_temptarget[1024] = "";
char k_metadata_dump_path[1024];

int k_error = -1;
int k_model = -1;
int k_region_psp = -1;
int k_region = -1;
int k_media = -1;
int k_tachyon = -1;
int k_baryon = -1;
int k_revid = -1;
int k_devstat = -1;
int k_mgrhwver = -1;
int k_sectors = -1;
int k_first_lba = -1;
int k_layer0 = -1;
int k_layer1 = -1;
int k_media_format_version = -1;
int k_sectors_vol0 = -1;
int k_sectors_vol1 = -1;
volatile int k_sectors_dumped, k_dump_total_sectors;
int k_full_stage = 0;
unsigned int k_full_system_sectors = 0;
int k_test = -1;

unsigned int k_crc32 = -1;
unsigned int k_full_crc32 = 0;

char k_spock[4] = "", k_lpnver[16] = "", k_umdfw[32] = "", k_umdpid[32] = "", k_umdvid[32] = "";

unsigned char k_pvd[2048] = {0};
char k_pvd_date[16] = {0}; 
char k_pvd_datetime[32] = {0}; 
char k_pvd_titleid[32] = {0}; 
char k_pvd_key[32] = {0};
char k_pvd_cat[16] = {0};
         
unsigned char pvd_VolumeCreationDateTime[17] = {0};
unsigned char k_dump_pvd_created[17];
unsigned char k_dump_log_pvd[2][2048];
unsigned char pvd_ApplicationUsed[512] = {0};

unsigned char xfer0[0x800] __attribute__ ((aligned(64)));
unsigned char xfer1[0x2000] __attribute__ ((aligned(64)));
unsigned char xfer2[0x800] __attribute__ ((aligned(64)));


/** Function defines **/ 

static KernelFunctions _ktbl; KernelFunctions*k_tbl = &_ktbl;

int   (*_sceKernelDelayThread)(int) = NULL;
int   (*_sceKernelExitDeleteThread)(int) = NULL;
int   (*_sceKernelGetModel)(void) = NULL;
int   (*_sceSysconGetBaryonVersion)(int*) = NULL;
int   (*_sceSysregGetTachyonVersion)(void) = NULL;
int   (*_sceIdStorageLookup)(int, int, void*, int) = NULL;
int   (*_sceSysregAtaBusClockEnable)(void) = NULL;
void* (*_sceUmdManGetUmdDrive)(int) = NULL;
int   (*_sceUmdExecInquiryCmd)(void*, int*, int*) = NULL;
void  (*_sceAtaDriveReset)(void) = NULL;
int   (*_sceUmdExecReadMKICmd)(void*, void*, unsigned int, void*) = NULL;
int   (*_sceUmdManGetIntrStateFlag)(void) = NULL;
void* (*_sceUmdManSPKGetMKI)(void) = NULL;
int   (*_sceUmdManGetDiscInfo)(void*) = NULL;
int   (*_sceUmdManGetDiscInfo4VSH)(void*) = NULL;
int   (*_sceUmdManActivate)(void) = NULL;
void  (*_sceKernelDcacheInvalidateRange)(const void*, unsigned int) = NULL;
int   (*_sceUmdExecReadUMDStructureCmd)(void*, void*, void*) = NULL;
int   (*_sceUmdExecReadDiscInfoCmd)(void*, unsigned short, void*) = NULL;
int   (*_sceUmdExecRead10Cmd)(void*, void*, void*, void*, void*, void*, void*) = NULL;
void* (*_sceUmdManGetUmdDiscInfo)(void) = NULL;
int   (*_sceUmdExecReadCapacityCmd)(int, void*, int, void*) = NULL;
int   (*_sceUmdManInit)(int) = NULL;
int   (*_sceUmdManSetEnableReadAhead)(int) = NULL;
int   (*_sceUmdManSPKStartStep1)(void) = NULL;
int   (*_sceUmdManSPKStartStep2)(void) = NULL;
int   (*_sceUmdManSPKStartStep3)(void) = NULL;
int   (*_sceUmdManSPKStartStep5)(void) = NULL;
int   (*_sceUmdManSPKRestart)(int) = NULL;
int   (*_sceUmdManEntry)(void) = NULL;
void  (*_sceUmdManUMDTaskHandler)(int) = NULL;
int   (*_sceUmdManGetErrorStatus)(void) = NULL;
int   (*_sceUmdManTaskEnqueue)(int, int) = NULL;
int   (*_sceUmdManLeptonReset)(void) = NULL;
void* (*_get_spock1_inbuf)(void) = NULL;
void* (*_get_spock1_outbuf)(void) = NULL;
void* (*_get_spock4_outbuf)(void) = NULL;
void* (*_get_spock5_outbuf)(void) = NULL;
int   (*_get_first_lba_of_volume)(void) = NULL;
int   (*_sceUmdManGetFmtVersion)(void) = NULL;
int   (*_sceKernelApplicationType)(void) = NULL;
int   (*_sceIdStorageReadLeaf)(u16, void*);
int   (*_vshChkregCheckRegion)(int a1, int a2) = NULL;
int   (*_sceUmdManValidateUmd)(void*, void*) = NULL;
void* (*_sceUmdManLPNGetVersion)(void) = NULL;
void* (*_sceKernelDcacheWritebackInvalidateRange)(const void *p, unsigned int size) = NULL;

//int   (*_sceUmdCheckMedium)(void) = NULL;

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** Helper Functions **/

int removePath(char *path) { // thx Flow
   SceUID dfd = k_tbl->KernelIODopen(path);
   if (dfd >= 0) {
      int res = 0;

      do {
         SceIoDirent dir;
         memset(&dir, 0, sizeof(SceIoDirent));

         res = k_tbl->KernelIODread(dfd, &dir);
         if (res > 0) {
            if (dir.d_name[0] != '.') {
               char new_path[512];
               sprintf(new_path, "%s/%s", path, dir.d_name);
               removePath(new_path);
            }
         }
      } while (res > 0);

      k_tbl->KernelIODclose(dfd);

      k_tbl->KernelIORmdir(path);
   } else {
      k_tbl->KernelIORemove(path);
   }

   return 0;
}
   
int getData(int lba, int size, unsigned char *retbuf) { // max of 4 Sectors like this (enough for PVD though)
   int ret = -1;

   _sceSysregAtaBusClockEnable(); // init spock
   _sceAtaDriveReset(); // reset
   
   *(unsigned int*)0xBDF00028 |= 0xF0013;
   
   AtaParams ata_params;
   memset(&ata_params, 0, sizeof(AtaParams));
   ata_params.lba = _get_first_lba_of_volume() + lba; // * 0x800 = 0x8000 PVD area
   ata_params.len = 4;
      
   memset(xfer1, 0, 0x2000);
   _sceKernelDcacheWritebackInvalidateRange(xfer1, 0x2000);
   
   ret = _sceUmdExecRead10Cmd(_sceUmdManGetUmdDrive(0), &ata_params, &xfer0, 0x2000,  &xfer1, &xfer2, 0b010);
   if(ret) { // error
      k_error = ret;
      return ret;
   }

   memcpy(retbuf, xfer1, size);
   return 0;
}

int extractFile(char *src, char *dest) {
   #ifdef DEBUG
   //sprintf(debugbuffer1, "%s", src); 
   #endif
   
   char isopath[256] = "";
   strcpy(isopath, src); // copying because strtok does operations directly on the string!!!
      
   int ret;   
   
   unsigned char mybuffer[2048] = "";
   char identifier[64] = "";
   
   //memset(mybuffer, 0, 2048);
   //sceKernelDcacheWritebackInvalidateRange(mybuffer, 2048);
   
   ret = getData(0x10, 0x800, mybuffer);
   if( ret < 0 ) return ret;
   if( mybuffer[0] != 0x1 || mybuffer[1] != 'C' || mybuffer[2] != 'D' ) return -1; // no valid PVD found
   
   int RootDirRecordLba = *(unsigned short*)&mybuffer[0x9E]; // correct ?
   #ifdef DEBUG
   //sprintf(debugbuffer1, "RootDirRecordLba %d", RootDirRecordLba); 
   #endif
   
   u32 LOCATION = RootDirRecordLba; // start from root
   u32 DATA_LEN = 0;
   
   /// loop path
   char *token = strtok(isopath, "/");
   while( token != NULL ) {
      
      //memset(mybuffer, 0, 2048);
      //sceKernelDcacheWritebackInvalidateRange(mybuffer, 2048);
      #ifdef DEBUG
      //sprintf(debugbuffer1, "token is '%s'", token); 
      //sceKernelDelayThread(4*1000*1000);
      #endif
      
      int offset = 0;
      DATA_LEN = 0;
      ret = getData(LOCATION, 0x800, mybuffer);
      if( ret < 0 ) return ret;
      
      while( mybuffer[offset] > 0) { /// loop entries in Directory Entry
      
         u8 LEN_DR = mybuffer[offset]; // Length of the directory entry
         #ifdef DEBUG
         //sprintf(debugbuffer1, "LEN_DR %d 0x%02X", LEN_DR, LEN_DR); 
         #endif
         
         u8 LEN_FI = mybuffer[offset+32]; // Length of the file identifier
         #ifdef DEBUG
         //sprintf(debugbuffer2, "LEN_FI %d 0x%02X", LEN_FI, LEN_FI); 
         #endif
   
         memset(identifier, 0, sizeof(identifier)); // clear
         strncpy(identifier, (char *)&mybuffer[offset+33], LEN_FI);
         
         #ifdef DEBUG
         //sprintf(debugbuffer1, "compare '%s' '%s'", identifier, token); 
         //sceKernelDelayThread(1*1000*1000);
         #endif
         
         if( strcmp(token, identifier) == 0 ) {
            LOCATION = mybuffer[offset+2] + (mybuffer[offset+3] << 8) + (mybuffer[offset+4] << 16) + (mybuffer[offset+5] << 24);     // reading integer (because alignment)
            DATA_LEN = mybuffer[offset+10] + (mybuffer[offset+11] << 8) + (mybuffer[offset+12] << 16) + (mybuffer[offset+13] << 24);  //(unsigned int*)&mybuffer[offset+10];
            #ifdef DEBUG
            //sprintf(debugbuffer2, "0x%X 0x%X 0x%X 0x%X", mybuffer[offset+10], mybuffer[offset+11], mybuffer[offset+12], mybuffer[offset+13]); 
            #endif
            break;
         }
         
         offset += LEN_DR;
      }
      
      token = strtok(NULL, "/"); // next
   }
   
   if( DATA_LEN == 0 ) // not found in last entry basically
      return -1;
   
   #ifdef DEBUG
   //sprintf(debugbuffer2, "LOCATION %d DATA_LEN %d", LOCATION, DATA_LEN); // where to find the file data
   #endif
   
   AtaParams ata_params;
   memset(&ata_params, 0, sizeof(AtaParams));
   ata_params.len = 4;
   
   
   SceUID fd = k_tbl->KernelIOOpen(dest, PSP_O_CREAT | PSP_O_WRONLY | PSP_O_TRUNC, 0777); // todo name
   if (fd < 0) {
      k_error = fd;
      #ifdef DEBUG
      sprintf(debugbuffer3, "ERROR 0x%08X", fd); 
      #endif
      return fd;
   }   

      
   u32 lba = _get_first_lba_of_volume() + LOCATION; // * 0x800 = 0x8000 PVD area;
   int i = 0;

   #ifdef DEBUG
   //sprintf(debugbuffer3, "lba = %d 0x%X", lba, lba); 
   #endif
   
   for (i = DATA_LEN; i > 0; i -= 0x2000, lba+=4) {
      ata_params.lba = lba;
      
      #ifdef DEBUG
      //sprintf(debugbuffer3, "i = 0x%08x", i); 
      //_sceKernelDelayThread(100000);
      #endif
      
      memset(xfer1, 0, 0x2000);
      _sceKernelDcacheWritebackInvalidateRange(xfer1, 0x2000);
   
      ret = _sceUmdExecRead10Cmd(_sceUmdManGetUmdDrive(0), &ata_params, &xfer0, 0x2000,  &xfer1, &xfer2, 0b010);
      if(ret){ // error - retry
         #ifdef DEBUG
         sprintf(debugbuffer3, "_sceUmdExecRead10Cmd = 0x%08x", ret);
         #endif
         _sceKernelDelayThread(10000);
         
         ret = _sceUmdExecRead10Cmd(_sceUmdManGetUmdDrive(0), &ata_params, &xfer0, 0x2000,  &xfer1, &xfer2, 0b010);
         if(ret) { // error still - abort
            #ifdef DEBUG
            sprintf(debugbuffer3, "_sceUmdExecRead10Cmd (retry) = 0x%08x", ret); 
            #endif
            k_tbl->KernelIOClose(fd);
            k_error = ret;
            return ret;
         }
      } 
      
      if( i / 0x2000 < 1 )
         k_tbl->KernelIOWrite(fd, &xfer1, i % 0x2000); // write rest
      else 
         k_tbl->KernelIOWrite(fd, &xfer1, 0x2000); // write full 4 Sectors
   }
   
   k_tbl->KernelIOClose(fd);
   return 0;
}

static const uint32_t crc32_table[256] = {
  0x00000000, 0x77073096, 0xee0e612c, 0x990951ba,
  0x076dc419, 0x706af48f, 0xe963a535, 0x9e6495a3,
  0x0edb8832, 0x79dcb8a4, 0xe0d5e91e, 0x97d2d988,
  0x09b64c2b, 0x7eb17cbd, 0xe7b82d07, 0x90bf1d91,
  0x1db71064, 0x6ab020f2, 0xf3b97148, 0x84be41de,
  0x1adad47d, 0x6ddde4eb, 0xf4d4b551, 0x83d385c7,
  0x136c9856, 0x646ba8c0, 0xfd62f97a, 0x8a65c9ec,
  0x14015c4f, 0x63066cd9, 0xfa0f3d63, 0x8d080df5,
  0x3b6e20c8, 0x4c69105e, 0xd56041e4, 0xa2677172,
  0x3c03e4d1, 0x4b04d447, 0xd20d85fd, 0xa50ab56b,
  0x35b5a8fa, 0x42b2986c, 0xdbbbc9d6, 0xacbcf940,
  0x32d86ce3, 0x45df5c75, 0xdcd60dcf, 0xabd13d59,
  0x26d930ac, 0x51de003a, 0xc8d75180, 0xbfd06116,
  0x21b4f4b5, 0x56b3c423, 0xcfba9599, 0xb8bda50f,
  0x2802b89e, 0x5f058808, 0xc60cd9b2, 0xb10be924,
  0x2f6f7c87, 0x58684c11, 0xc1611dab, 0xb6662d3d,
  0x76dc4190, 0x01db7106, 0x98d220bc, 0xefd5102a,
  0x71b18589, 0x06b6b51f, 0x9fbfe4a5, 0xe8b8d433,
  0x7807c9a2, 0x0f00f934, 0x9609a88e, 0xe10e9818,
  0x7f6a0dbb, 0x086d3d2d, 0x91646c97, 0xe6635c01,
  0x6b6b51f4, 0x1c6c6162, 0x856530d8, 0xf262004e,
  0x6c0695ed, 0x1b01a57b, 0x8208f4c1, 0xf50fc457,
  0x65b0d9c6, 0x12b7e950, 0x8bbeb8ea, 0xfcb9887c,
  0x62dd1ddf, 0x15da2d49, 0x8cd37cf3, 0xfbd44c65,
  0x4db26158, 0x3ab551ce, 0xa3bc0074, 0xd4bb30e2,
  0x4adfa541, 0x3dd895d7, 0xa4d1c46d, 0xd3d6f4fb,
  0x4369e96a, 0x346ed9fc, 0xad678846, 0xda60b8d0,
  0x44042d73, 0x33031de5, 0xaa0a4c5f, 0xdd0d7cc9,
  0x5005713c, 0x270241aa, 0xbe0b1010, 0xc90c2086,
  0x5768b525, 0x206f85b3, 0xb966d409, 0xce61e49f,
  0x5edef90e, 0x29d9c998, 0xb0d09822, 0xc7d7a8b4,
  0x59b33d17, 0x2eb40d81, 0xb7bd5c3b, 0xc0ba6cad,
  0xedb88320, 0x9abfb3b6, 0x03b6e20c, 0x74b1d29a,
  0xead54739, 0x9dd277af, 0x04db2615, 0x73dc1683,
  0xe3630b12, 0x94643b84, 0x0d6d6a3e, 0x7a6a5aa8,
  0xe40ecf0b, 0x9309ff9d, 0x0a00ae27, 0x7d079eb1,
  0xf00f9344, 0x8708a3d2, 0x1e01f268, 0x6906c2fe,
  0xf762575d, 0x806567cb, 0x196c3671, 0x6e6b06e7,
  0xfed41b76, 0x89d32be0, 0x10da7a5a, 0x67dd4acc,
  0xf9b9df6f, 0x8ebeeff9, 0x17b7be43, 0x60b08ed5,
  0xd6d6a3e8, 0xa1d1937e, 0x38d8c2c4, 0x4fdff252,
  0xd1bb67f1, 0xa6bc5767, 0x3fb506dd, 0x48b2364b,
  0xd80d2bda, 0xaf0a1b4c, 0x36034af6, 0x41047a60,
  0xdf60efc3, 0xa867df55, 0x316e8eef, 0x4669be79,
  0xcb61b38c, 0xbc66831a, 0x256fd2a0, 0x5268e236,
  0xcc0c7795, 0xbb0b4703, 0x220216b9, 0x5505262f,
  0xc5ba3bbe, 0xb2bd0b28, 0x2bb45a92, 0x5cb36a04,
  0xc2d7ffa7, 0xb5d0cf31, 0x2cd99e8b, 0x5bdeae1d,
  0x9b64c2b0, 0xec63f226, 0x756aa39c, 0x026d930a,
  0x9c0906a9, 0xeb0e363f, 0x72076785, 0x05005713,
  0x95bf4a82, 0xe2b87a14, 0x7bb12bae, 0x0cb61b38,
  0x92d28e9b, 0xe5d5be0d, 0x7cdcefb7, 0x0bdbdf21,
  0x86d3d2d4, 0xf1d4e242, 0x68ddb3f8, 0x1fda836e,
  0x81be16cd, 0xf6b9265b, 0x6fb077e1, 0x18b74777,
  0x88085ae6, 0xff0f6a70, 0x66063bca, 0x11010b5c,
  0x8f659eff, 0xf862ae69, 0x616bffd3, 0x166ccf45,
  0xa00ae278, 0xd70dd2ee, 0x4e048354, 0x3903b3c2,
  0xa7672661, 0xd06016f7, 0x4969474d, 0x3e6e77db,
  0xaed16a4a, 0xd9d65adc, 0x40df0b66, 0x37d83bf0,
  0xa9bcae53, 0xdebb9ec5, 0x47b2cf7f, 0x30b5ffe9,
  0xbdbdf21c, 0xcabac28a, 0x53b39330, 0x24b4a3a6,
  0xbad03605, 0xcdd70693, 0x54de5729, 0x23d967bf,
  0xb3667a2e, 0xc4614ab8, 0x5d681b02, 0x2a6f2b94,
  0xb40bbe37, 0xc30c8ea1, 0x5a05df1b, 0x2d02ef8d,
};

typedef struct {
    uint32_t value;
} crc32_ctx;

void crc32_init(crc32_ctx *ctx) {
    ctx->value = 0xFFFFFFFFu;
}

void crc32_update(crc32_ctx *ctx, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = ctx->value;

    for (size_t i = 0; i < len; ++i) {
        crc = (crc >> 8) ^ crc32_table[(crc ^ p[i]) & 0xFF];
    }

    ctx->value = crc;
}

uint32_t crc32_final(crc32_ctx *ctx) {
    return ctx->value ^ 0xFFFFFFFFu;
}


/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** Operations **/

void GetDiscInfo() {
   flag_getinfo = INPROGRESS;
  
   int ret; 
  
   /// disc info
   ret = _sceUmdManGetDiscInfo4VSH(&k_discInfo); // beware - the info from previous UMD is cached somewhere!
   if( ret != 0 ) { // Error
      #ifdef DEBUG
      sprintf(debugbuffer2, "ERR sceUmdManGetDiscInfo4VSH 0x%08X", ret); 
      #endif
     flag_getinfo = ERROR;
     return;
     
   } else { // Success
      k_media = k_discInfo.uiMediaType;
      k_region = k_discInfo.uiRegionId;
      #ifdef DEBUG
      sprintf(debugbuffer2, "Media 0x%X, Region 0x%X", k_discInfo.uiMediaType, k_discInfo.uiRegionId); 
      #endif
     
     if( k_media == 0 && k_region == 0 ) { // something is wrong
       flag_getinfo = ERROR;
        return;
     }
   }
  
   /// media format
   k_media_format_version = _sceUmdManGetFmtVersion(); // 0 = one volume, 1 = two volumes, -1 uninit
   #ifdef DEBUG
   //sprintf(debugbuffer3, "MEDIA FORMAT VERSION = 0x%08x", k_media_format_version);
   #endif

   /// total sectors
   unsigned char b_cap[8] = {0};
   ret = _sceUmdExecReadCapacityCmd(0x25, _sceUmdManGetUmdDrive(0), 8, b_cap);
   k_sectors = _ES32(*(unsigned int*)&b_cap); // UMDT-99813 reports 0xD8180 sectors (dual-layer PTP, 0x6C0C0 per layer).
   #ifdef DEBUG
   //sprintf(debugbuffer3, "_sceUmdExecReadCapacityCmd = 0x%08x", ret); 
   #endif
  
   /// first LBA (for mounted volume)
   k_first_lba = _get_first_lba_of_volume(); // 0 for the first volume
   #ifdef DEBUG
   //sprintf(debugbuffer3, "k_first_lba = 0x%08x\n", k_first_lba);
   #endif
  
   flag_getinfo = DONE;
}
   
void ValidateUMD() {
  flag_validate = INPROGRESS;  
  
  //int ret;
  int i, j, k;
  
  //_sceKernelDelayThread(500);
  
  //static u8 leafbuf[512];
  //ret = _sceIdStorageReadLeaf(0x0102, leafbuf);
  
  #ifdef DEBUG
  //sprintf(debugbuffer3, "ValidateUMD");
  #endif
  
  for(i = 0x8; k_DKI[i+7] == 0x80; i+=0x8) { // loop DKI entries
    for(k = 0, j = 0x10; k < k_MKI[0xC]; k++, j+=0x18) { // loop MKI entries
      #ifdef DEBUG
      //sprintf(debugbuffer3, "Comp: 0x%08x with 0x%08x", *(unsigned int*)&k_DKI[i], *(unsigned int*)&k_MKI[j]);
      //_sceKernelDelayThread(1000000); // 1 sec
      #endif
      //ret = _sceUmdManValidateUmd(*(unsigned int*)&k_DKI[i], *(unsigned int*)&k_DKI[i+8]); // validate official way (untested)
      if( *(unsigned int*)&k_DKI[i] == *(unsigned int*)&k_MKI[j] && *(unsigned int*)&k_DKI[i+0x4] == *(unsigned int*)&k_MKI[j+0x4] ) { // match found!
         flag_validate = DONE;
         #ifdef DEBUG
         sprintf(debugbuffer3, "Key Match for 0x%X", *(unsigned int*)&k_DKI[i]);
         #endif
         return; //goto IdleLoop;
      }
    }
  }
  #ifdef DEBUG
  sprintf(debugbuffer3, "No Key Match!");
  #endif
  /////////////////
  
  /// PSP does it like this:
  
  //read leaf 0x102
  
  //int params[2] = {0}; // vshmain somewhere
  //params[0] = "params_size aligned"
  //params[1] = "media_type"  eg 0x80000000
  //params[2] = "region_code" eg 0x21 (Video, region UC2)
  
  //_vshChkregCheckRegion(&params[1], &params[2]); // == 1 then continue (tested against leaf 0x102)
  //_sceChkregCheckRegion(0x80000000, 0x21); // == 1 then continue (tested against leaf 0x102)
  
  //int test = _sceUmdManValidateUmd(_sceUmdManGetUmdDrive(0), &params); // ret 0 is bad, 1 is good! basically checks if (params[1] | params[2]) is in MKI
  #ifdef DEBUG
  ///sprintf(debugbuffer3, "_sceUmdManValidateUmd = 0x%08x\n", test);
  #endif
  
  flag_validate = ERROR;
}

static void CopyPvdField(char *target, size_t capacity, const unsigned char *start, const unsigned char *end) {
  while( end > start && end[-1] == ' ' )
    end--;
  size_t length = end - start;
  if( length >= capacity )
    length = capacity - 1;
  memcpy(target, start, length);
  target[length] = 0;
}

static void ReadPvdApplicationUse(void) {
  const unsigned char *start = pvd_ApplicationUsed;
  const unsigned char *end = memchr(start, 0, sizeof(pvd_ApplicationUsed));
  if( end == NULL )
    end = start + sizeof(pvd_ApplicationUsed);

  k_pvd_titleid[0] = k_pvd_key[0] = k_pvd_cat[0] = 0;
  const unsigned char *first = memchr(start, '|', end - start);
  if( first == NULL )
    return;
  const unsigned char *second = memchr(first + 1, '|', end - (first + 1));
  if( second == NULL )
    return;

  const unsigned char *category_end = memchr(second + 1, ' ', end - (second + 1));
  CopyPvdField(k_pvd_titleid, sizeof(k_pvd_titleid), start, first);
  CopyPvdField(k_pvd_key, sizeof(k_pvd_key), first + 1, second);
  CopyPvdField(k_pvd_cat, sizeof(k_pvd_cat), second + 1, category_end != NULL ? category_end : end);
}

void ReadPVD() {
  flag_read_pvd = INPROGRESS;
  
  int ret;
  AtaParams ata_params;
  
  _sceSysregAtaBusClockEnable(); // init spock
  _sceAtaDriveReset(); // reset

  *(unsigned int*)0xBDF00028 |= 0xF0013; // https://www.psdevwiki.com/psp/Hardware_Registers#0xBDF00000:_SPOCK
           
  memset(&ata_params, 0, sizeof(AtaParams));
  ata_params.lba = k_first_lba + 16; // * 0x800 = 0x8000 PVD area
  ata_params.len = 4;
  
  memset(xfer1, 0, 0x2000);
  _sceKernelDcacheWritebackInvalidateRange(xfer1, 0x2000);
  
  ret = _sceUmdExecRead10Cmd(_sceUmdManGetUmdDrive(0), &ata_params, &xfer0, 0x2000,  &xfer1, &xfer2, 0b010);
  if(ret) { // error
    flag_read_pvd = ERROR;
    k_error = ret;
    #ifdef DEBUG
    sprintf(debugbuffer1, "ERROR READ PVD"); 
    #endif
    return; //goto IdleLoop;
  } 
      
  ////////////// https://wiki.osdev.org/ISO_9660 /////////////////////////////
  if( xfer1[0] == 0x1 && memcmp(xfer1 + 1, "CD001", 5) == 0 ) {
    memcpy(k_pvd, &xfer1, 2048);
    memcpy(pvd_VolumeCreationDateTime, &xfer1[813], 17);
    memcpy(pvd_ApplicationUsed, &xfer1[883], 512);
    
	
    /// Creation Date
    sprintf(k_pvd_date, "%c%c%c%c-%c%c-%c%c", pvd_VolumeCreationDateTime[0], pvd_VolumeCreationDateTime[1], pvd_VolumeCreationDateTime[2], pvd_VolumeCreationDateTime[3], pvd_VolumeCreationDateTime[4], pvd_VolumeCreationDateTime[5], pvd_VolumeCreationDateTime[6], pvd_VolumeCreationDateTime[7]);
    sprintf(k_pvd_datetime, "%c%c%c%c-%c%c-%c%c %c%c:%c%c", pvd_VolumeCreationDateTime[0], pvd_VolumeCreationDateTime[1], pvd_VolumeCreationDateTime[2], pvd_VolumeCreationDateTime[3], pvd_VolumeCreationDateTime[4], pvd_VolumeCreationDateTime[5], pvd_VolumeCreationDateTime[6], pvd_VolumeCreationDateTime[7], pvd_VolumeCreationDateTime[8], pvd_VolumeCreationDateTime[9], pvd_VolumeCreationDateTime[10], pvd_VolumeCreationDateTime[11]);
      
    
    ReadPvdApplicationUse();

    #ifdef DEBUG
    sprintf(debugbuffer1, "%s | %s | %s", k_pvd_titleid, k_pvd_key, k_pvd_cat); 
    #endif
    
  } else {
    #ifdef DEBUG
    sprintf(debugbuffer1, "ERROR NO PVD"); 
    #endif
    flag_read_pvd = ERROR;
    return; //goto IdleLoop;
  }
  
  //////////////

  flag_read_pvd = DONE;
}

void SanitizeDumpFilename(char *name) {
   char *out = name;
   for( const unsigned char *in = (const unsigned char *)name; *in; ++in ) {
      if( *in >= 0x20 && *in != 0x7F && !strchr("\"*/:<>?\\|", *in) )
         *out++ = *in;
   }
   while( out > name && (out[-1] == ' ' || out[-1] == '.') )
      --out;
   *out = 0;
}

void DumpPVD() {
  flag_dump_pvd = INPROGRESS;
  
  SceUID fd = 0;
  
  if( flag_read_pvd == DONE ) {
    
    char pvdtarget[256] = {0};
    if( k_pvd_titleid[0] != 0 ) {
      sprintf(pvdtarget, k_media_format_version ? (k_first_lba ? "ms0:/%s_%s_PVD_vol1.bin" : "ms0:/%s_%s_PVD_vol0.bin") : "ms0:/%s_PVD.bin", k_pvd_titleid, k_pvd_key); 
    } else sprintf(pvdtarget, k_media_format_version ? (k_first_lba ? "ms0:/PVD_vol1.bin" : "ms0:/PVD_vol0.bin") : "ms0:/PVD.bin"); 
      
    SanitizeDumpFilename(pvdtarget + sizeof("ms0:/") - 1);
    fd = k_tbl->KernelIOOpen(pvdtarget, PSP_O_CREAT | PSP_O_WRONLY, 0777);
    if (fd >= 0) {
      k_tbl->KernelIOWrite(fd, k_pvd, 0x800); // 0x800 is umd_sector_size
      k_tbl->KernelIOClose(fd);
    } 
  }
  
  flag_dump_pvd = DONE;
}

void GetContent() {
  flag_content = INPROGRESS;
  
  int ret;
   
  /******************** https://www.cdroller.com/htm/readdata.html *********************************************************
  
  AngerMan -> ICON0.PNG             Size 23810  LBA 20528      
  AngerMan -> PARAM.SFO             Size 244    LBA 20688
  
  DemoDisc -> PSP_GAME/ICON0.PNG    Size 7134   LBA 22080
  
  DemoDisc -> PSP_GAME/PARAM.SFO    Size 472    LBA 21920
  DemoDisc -> UMD_AUDIO/PARAM.SFO   Size 280    LBA 21952
  DemoDisc -> UMD_VIDEO/PARAM.SFO   Size 244    LBA 21936
  
  1 Read the PVD in to memory. Bytes 156-189 contain the root directory entry.
  2 Load the root directory by reading the LBA and Length values in this root directory entry.
  3 Scan the directory entry identifiers for 'BOOT;1'.
  4 If found, use the LBA and length values to load the 'BOOT' directory in to memory.
  5 Repeat steps 3 and 4 for the file identifier 'MYLOADER;1'.
  6 Scan the 'MYLOADER' directory for 'STAGE2.BIN;1'. If found, you can now use the LBA value to load your file in to memory.
  
  ***************************************************************************************************************************/   
  #ifdef DEBUG
  //sprintf(debugbuffer1, "GetContent"); 
  #endif
  
  k_tbl->KernelIOMkdir("extracted", 0777); // if not there yet (todo - recursively inside extractFile func?)
  
  extractFile("PSP_GAME/ICON0.PNG", "extracted/GAME_ICON0.PNG");
  ret = extractFile("PSP_GAME/PARAM.SFO", "extracted/GAME_PARAM.SFO");
  if( ret == 0 ) 
    GAME = TRUE;
  
  extractFile("UMD_VIDEO/ICON0.PNG", "extracted/VIDEO_ICON0.PNG");
  ret = extractFile("UMD_VIDEO/PARAM.SFO", "extracted/VIDEO_PARAM.SFO");
  if( ret == 0 ) 
    VIDEO = TRUE;
  
  extractFile("UMD_AUDIO/ICON0.PNG", "extracted/AUDIO_ICON0.PNG");
  ret = extractFile("UMD_AUDIO/PARAM.SFO", "extracted/AUDIO_PARAM.SFO");
  if( ret == 0 ) 
    AUDIO = TRUE;
  
  ret = extractFile("PSP_GAME/SYSDIR/UPDATE/PARAM.SFO", "extracted/UPDATE_PARAM.SFO");
  if( ret == 0 ) 
    UPDATE = TRUE;
  
  #ifdef DEBUG
  sprintf(debugbuffer2, "GAME %d, AUDIO %d, VIDEO %d, UPDATE %d", GAME, AUDIO, VIDEO, UPDATE); 
  #endif
  
  /// read SFO ID, Title, version
  // ? here

  
  flag_content = DONE;
}
  
void ReadMki() {
   flag_read_mki = INPROGRESS;
  
   unsigned char *MKI = _sceUmdManSPKGetMKI(); // cached too it seems
   if( MKI != NULL ) { 
      #ifdef DEBUG
      //sprintf(debugbuffer2, "ERR _sceUmdManSPKGetMKI 0x%08X", ret); 
      //sprintf(debugbuffer3, "MKI Entries %d, Volumes %d", MKI[0xC], MKI[0x2]+1);
      #endif
    
      /** format_ver ***************
       00 00 00 00   - ver 0
       00 00 01 00   - ver 1
       00 01 00 00   - ver 2
    
       if( mki_version & 0x10000) != 0
         return "ver 1"
	   
       if (mki_version & 0x100) != 0
         return "ver 2"
      ******************************/
      #ifdef DEBUG
      sprintf(debugbuffer3, "MKI Entries %d, Format %d", MKI[0xC], MKI[0x1] ? 2 : (MKI[0x2] ? 1 : 0)); 
      #endif
      memcpy(&k_MKI, MKI, sizeof(k_MKI)); // copy to my array for use in menu
    
    
      /// Multi-volume layout
      if( k_MKI[0x2] /* k_media_format_version */  ) { // two volumes
        int offset = 0x10 + k_MKI[0xC] * 0x18 + 0x10; // skip header + skip Entries + skip key 
        k_sectors_vol0 = *(int*)&k_MKI[offset];
        k_sectors_vol1 = k_sectors - k_sectors_vol0;
      }
   
      flag_read_mki = DONE;
      return;
   }
   
   flag_read_mki = ERROR;
}

void FormatDiscMetadataPath(char *target, size_t size, const char *suffix, int preservation) {
   if( preservation || (flag_sfo == DONE && k_targetname[0] != 0) ) {
      snprintf(target, size, "%s%s_%s.bin", k_targetpath, k_targetname, suffix);
   } else if( flag_read_pvd == DONE && k_pvd_titleid[0] != 0 ) {
      snprintf(target, size, "%s%s_%s_%s.bin", k_targetpath, k_pvd_titleid, k_pvd_key, suffix);
      SanitizeDumpFilename(target + strlen(k_targetpath));
   } else {
      snprintf(target, size, "ms0:/ISO/UMD9660_%s.bin", suffix);
   }
}

static int SaveDiscMetadata(const void *data, int size, const char *suffix, int preservation) {
   k_tbl->KernelIOMkdir("ms0:/ISO", 0777);
   k_tbl->KernelIOMkdir("ms0:/ISO/VIDEO", 0777);

   char *target = k_metadata_dump_path;
   FormatDiscMetadataPath(target, sizeof(k_metadata_dump_path), suffix, preservation);

   SceUID fd = k_tbl->KernelIOOpen(target, PSP_O_CREAT | PSP_O_WRONLY | PSP_O_TRUNC, 0777);
   if( fd < 0 )
      return fd;

   int written = k_tbl->KernelIOWrite(fd, data, size);
   int closed = k_tbl->KernelIOClose(fd);
   if( written != size || closed < 0 ) {
      k_tbl->KernelIORemove(target);
      return written < 0 ? written : (closed < 0 ? closed : -1);
   }
   return 0;
}

static int DumpMki(int preservation) {
   flag_dump_mki = INPROGRESS;
   int result = flag_read_mki == DONE ? SaveDiscMetadata(k_MKI, sizeof(k_MKI), "MKI", preservation) : -1;
   flag_dump_mki = result == 0 ? DONE : ERROR;
   return result;
}

void ReadPfi() {
   flag_read_pfi = INPROGRESS;
 
   int ret;   
   unsigned char PFI[2064] = {};
  
   PFI[9] = 8; // Allocation length
   ret = _sceUmdExecReadUMDStructureCmd(_sceUmdManGetUmdDrive(0), PFI, &PFI[12]);
   if( ret < 0 ) {
      flag_read_pfi = ERROR;
      return;
   }
  
   #ifdef DEBUG
   sprintf(debugbuffer2, "_sceUmdExecReadUMDStructureCmd() = 0x%08x", ret); 
   #endif
  
   memcpy(&k_PFI, &PFI[16], sizeof(k_PFI)-16); // copy to my array for use in menu
  
   flag_read_pfi = DONE;
}

static int DumpPfi(int preservation) {
   flag_dump_pfi = INPROGRESS;
   int result = flag_read_pfi == DONE ? SaveDiscMetadata(k_PFI, 0x800, "PFI", preservation) : -1;
   flag_dump_pfi = result == 0 ? DONE : ERROR;
   return result;
}
 
void ReadSpock45() {
   flag_read_spk = INPROGRESS;
  
   //_sceUmdManSPKRestart(0xB0);
   //memcpy(k_spk1, _get_spock1_outbuf(), 0x1C);
  
   memcpy(k_spk4, _get_spock4_outbuf(), 0x8);
   memcpy(k_spk5, _get_spock5_outbuf(), 0x10);
  
   flag_read_spk = DONE;
}

static int spock9_user_volume_patched;

void PatchSpock9() {
  if( flag_patch_spock9 == PATCH ) {
    int appli_type = _sceKernelApplicationType();
    //printf("APPLICATION TYPE = 0x%08x\n", appli_type);
      
    int value = *(unsigned int*)(_sceUmdExecRead10Cmd - 0x4930);
    //printf("Orig value = 0x%08x\n", value);
    value = (value & 0xFFFF0000) | (appli_type & 0xFFFF);
    //printf("New value  = 0x%08x\n", value);
    *(unsigned int*)(_sceUmdExecRead10Cmd - 0x4930) = value;
    spock9_user_volume_patched = 1;
  }
  
  if( flag_patch_spock9 == UNPATCH && spock9_user_volume_patched ) {
    *(unsigned int*)(_sceUmdExecRead10Cmd - 0x4930) = 0x240C0100;
    spock9_user_volume_patched = 0;
  }
  
  flag_patch_spock9 = DONE;
}

enum {
  DISC_ID_PFI_SIZE = 0x12,
  DISC_ID_MAX_MKI_SIZE = 0x10 + 0xFF * 0x18 + 0x10 + 4
};

static struct {
  unsigned char pfi[DISC_ID_PFI_SIZE];
  unsigned char mki[DISC_ID_MAX_MKI_SIZE];
  size_t mki_size;
  int transition;
} swap_disc;

static size_t CurrentDiscIdentitySize(void) {
  if( flag_reset == START || flag_reset == INPROGRESS || disc_removed ||
      flag_getinfo != DONE || flag_read_pfi != DONE || flag_read_mki != DONE ||
      k_media_format_version != 1 || k_MKI[0x02] != 1 || k_sectors_vol0 <= 0 )
    return 0;

  // Compare the MKI header, entries and volume layout, and omit unused padding.
  return 0x10 + k_MKI[0x0C] * 0x18 + 0x10 + 4;
}

int CaptureSwapDiscFingerprint(void) {
  swap_disc.mki_size = CurrentDiscIdentitySize();
  if( !swap_disc.mki_size )
    return 0;

  swap_disc.transition = k_sectors_vol0;
  memcpy(swap_disc.pfi, k_PFI, sizeof(swap_disc.pfi));
  memcpy(swap_disc.mki, k_MKI, swap_disc.mki_size);
  return 1;
}

int SwapDiscFingerprintMatches(void) {
  size_t size = CurrentDiscIdentitySize();
  return size != 0 && size == swap_disc.mki_size && k_sectors_vol0 == swap_disc.transition &&
         memcmp(swap_disc.pfi, k_PFI, sizeof(swap_disc.pfi)) == 0 &&
         memcmp(swap_disc.mki, k_MKI, size) == 0;
}

static void FullDumpAbort() {
  if( k_full_stage == 2 ) k_tbl->KernelIORemove(k_temptarget);
  k_full_stage = 0;
}

void CaptureDumpLogPvd(void) {
  int slot = k_media_format_version == 1 && k_first_lba > 0;
  if( flag_read_pvd == DONE && !k_dump_log_pvd[slot][0] )
    memcpy(k_dump_log_pvd[slot], k_pvd, sizeof(k_pvd));
}

void DumpDisc() {
  int full_stage = k_full_stage;
  if( full_stage == 2 && (!SwapDiscFingerprintMatches() || k_first_lba <= 0 ||
                           (u32)k_first_lba != k_full_system_sectors) ) {
    flag_dump_umd = DISC_MISMATCH;
    return;
  }

  CaptureDumpLogPvd();

  if( dump_preservation && full_stage != 2 ) {
    int result = DumpPfi(1);
    if( result == 0 && flag_dump_umd == START && !disc_removed )
      result = DumpMki(1);

    if( result < 0 || flag_dump_umd != START || disc_removed ) {
      FullDumpAbort();
      if( flag_dump_umd == START ) {
        k_error = disc_removed ? -45 : result;
        flag_dump_umd = ERROR;
      }
      return;
    }
  }

  flag_dump_umd = INPROGRESS;

  int ret;
  AtaParams ata_params;
  
  _sceSysregAtaBusClockEnable(); // init spock
  _sceAtaDriveReset(); // reset

  int driveNum = _sceUmdManGetUmdDrive(0);
  #ifdef DEBUG
  sprintf(debugbuffer1, "sceUmdManGetUmdDrive() = 0x%08x", driveNum); 
  #endif

  *(unsigned int*)0xBDF00028 |= 0xF0013; // https://www.psdevwiki.com/psp/Hardware_Registers#0xBDF00000:_SPOCK

  /// getting interrupt state flag..
  ret = _sceUmdManGetIntrStateFlag();
  if ((ret & 4) != 0) { // failed
    #ifdef DEBUG
    sprintf(debugbuffer2, "sceUmdManGetIntrStateFlag = 0x%08x", ret); 
    #endif
    FullDumpAbort();
    flag_dump_umd = ERROR;
    k_error = ret;
    return; //goto IdleLoop;
  }
  #ifdef DEBUG
  sprintf(debugbuffer2, "sceUmdManGetIntrStateFlag = 0x%08x", ret); 
  #endif


  unsigned int ENDSECTOR = (k_media_format_version ? (k_first_lba ? k_sectors : k_sectors_vol0) : k_sectors); // we dump-loop up to this sector
  if( ENDSECTOR <= 0 ) { // error
    FullDumpAbort();
    flag_dump_umd = ERROR;
    k_error = -1;
    return; //goto IdleLoop;
  }
  
  /// The PVD can declare fewer sectors than the volume extent.
  /// Sony's professional generator defaults to a 0x5400-sector SYSTEM reservation with updater preparation.
  /// Preserve the entire reported SYSTEM extent in the first stage of a full-disc dump.
  int PVD_SIZE = *(int*)&k_pvd[0x50];
  #ifdef DEBUG
  //sprintf(debugbuffer1, "ENDSECTOR = 0x%X", ENDSECTOR);
  #endif
  if( full_stage != 1 && PVD_SIZE > 0 && *(int*)&k_pvd[0] == 0x30444301) { // check valid PVD (also so that UMDT-99813 dumping still works - because its NOT adjusted)
    int SIZE = (k_media_format_version ? (k_first_lba ? k_sectors_vol1 : k_sectors_vol0) : k_sectors);
    #ifdef DEBUG
    //sprintf(debugbuffer2, "PVD_SIZE = 0x%08X     SIZE = 0x%08X", PVD_SIZE, SIZE); 
    #endif
    if( PVD_SIZE < SIZE )
      ENDSECTOR -= SIZE - PVD_SIZE; // so we dump only up to the actual ISO size
  }

  //k_sectors = ENDSECTOR = 1024; // overwrite for testing

  #ifdef DEBUG
  sprintf(debugbuffer3, "ENDSECTOR = 0x%X", ENDSECTOR);
  #endif
  
  memset(&ata_params, 0, sizeof(AtaParams));
  ata_params.len = 4;
  
  if( full_stage != 2 ) {
    if( full_stage == 1 ) // full-disc preservation uses no volume suffix
      sprintf(k_target, "%s%s.iso", k_targetpath, k_targetname);
    else 
      sprintf(k_target, "%s%s%s.iso", k_targetpath, k_targetname, k_media_format_version ? (k_first_lba ? "_USER" : "_SYSTEM") : ""); //  "_vol1" : "_vol0"
    sprintf(k_temptarget, "%s%s.part", k_targetpath, "UMD9660"); // will be renamed on success
    
    k_tbl->KernelIORemove(k_target); // existing .iso
    k_tbl->KernelIORemove(k_temptarget); // .part file (just to be save)
  }
  
  k_tbl->KernelIOMkdir("ms0:/ISO", 0777); // if not there yet
  k_tbl->KernelIOMkdir("ms0:/ISO/VIDEO", 0777); // if not there yet
  
  
  SceUID fd = (full_stage == 2) ? k_tbl->KernelIOOpen(k_temptarget, PSP_O_WRONLY | PSP_O_APPEND, 0777) 
                                : k_tbl->KernelIOOpen(k_temptarget, PSP_O_CREAT | PSP_O_WRONLY | PSP_O_TRUNC, 0777); // todo name
  if (fd < 0) {
    FullDumpAbort();
    flag_dump_umd = ERROR;
    k_error = fd;
    return; //goto IdleLoop;
  }
  
  crc32_ctx ctx;
  if( full_stage == 2 ) ctx.value = k_full_crc32; // continue running CRC
  else crc32_init(&ctx);
   
  int mode = 0b010; // bit 0 enables xfer0, bit 1 enables xfer1, bit 2 enables xfer2
  u32 lba = 0;
  u32 steps = 1;
  k_sectors_dumped = (full_stage == 2) ? k_full_system_sectors : 0;
  // Stage 1 can estimate the whole disc. Stage 2 knows the final USER extent.
  k_dump_total_sectors = full_stage == 1 ? k_sectors : ENDSECTOR - (full_stage == 2 ? 0 : k_first_lba);

  for (lba = k_first_lba; lba < ENDSECTOR; ) { // lba+=4
    steps = 1; // only one sector 
    mode = 0b001; // use xfer0
    if( lba + 4 < ENDSECTOR ) { // we can dump 4 sectors in one go (which is max)
      steps = 4;
      mode = 0b010; // use xfer1
    }
   
   /************************************
     0b001 - xfer0 used
     0b010 - xfer1 used
     0b100 - xfer2 used
     0b011 - xfer0 and xfer1 used
     0b101 - xfer0 and xfer2 used
     0b110 - xfer1 and xfer2 used
     0b111 - xfer0, xfer1 and xfer2 used
   *************************************/
   
    ata_params.lba = lba;
    ata_params.len = steps;
   
    if( disc_removed || flag_dump_umd == ABORT || flag_dump_umd == ERROR ) {
      k_tbl->KernelIOClose(fd);
      k_tbl->KernelIORemove(k_temptarget); // delete .part file
      k_full_stage = 0;
      if( disc_removed ) k_error = -45;
      else if( flag_dump_umd == ABORT ) k_error = 0;
      else if( flag_dump_umd == ERROR ) k_error = -2; // Memory Stick ejected
      return; //goto IdleLoop;
    }

    memset(xfer0, 0, 0x800);
    memset(xfer1, 0, 0x2000);
    _sceKernelDcacheWritebackInvalidateRange(xfer0, 0x800);
    _sceKernelDcacheWritebackInvalidateRange(xfer1, 0x2000);
  
    ret = _sceUmdExecRead10Cmd(driveNum, &ata_params, &xfer0, 0x800 * steps, &xfer1, &xfer2, mode);
    if(ret){ // error - retry
      #ifdef DEBUG
      sprintf(debugbuffer3, "_sceUmdExecRead10Cmd = 0x%08x", ret); 
      #endif
      _sceKernelDelayThread(10000);
      
      
      ret = _sceUmdExecRead10Cmd(driveNum, &ata_params, &xfer0, 0x800 * steps, &xfer1, &xfer2, mode);
      if(ret) { // error still - abort
         #ifdef DEBUG
         sprintf(debugbuffer3, "_sceUmdExecRead10Cmd (retry) = 0x%08x", ret); 
         #endif
         flag_dump_umd = ERROR;
         k_tbl->KernelIOClose(fd);
         k_tbl->KernelIORemove(k_temptarget); // delete .part file
         k_full_stage = 0;
         k_error = ret;
         return; //goto IdleLoop;
      }
    }
	
    const void *data = steps == 1 ? xfer0 : xfer1;
    int bytes = steps * 0x800;
    ret = k_tbl->KernelIOWrite(fd, data, bytes);
    if( ret != bytes ) {
      k_tbl->KernelIOClose(fd);
      k_tbl->KernelIORemove(k_temptarget);
      k_full_stage = 0;
      k_error = ret < 0 ? ret : -1;
      flag_dump_umd = ERROR;
      return;
    }
    crc32_update(&ctx, data, bytes);
    k_sectors_dumped += steps;
    lba += steps;
  }
  ret = k_tbl->KernelIOClose(fd);
  if( ret < 0 || disc_removed ) {
    k_tbl->KernelIORemove(k_temptarget);
    k_full_stage = 0;
    k_error = disc_removed ? -45 : ret;
    flag_dump_umd = ERROR;
    return;
  }

  if( full_stage == 1 ) {
    k_full_crc32 = ctx.value;
    k_full_system_sectors = ENDSECTOR;
    k_full_stage = 2;
    flag_dump_umd = DONE;
    return;
  }
  
  k_crc32 = crc32_final(&ctx);
  
  /// rename "UMD9660.part" to final "xyz.iso" name (TODO - JP/CHINESE/RU etc chars)
  // (The text encoding for PARAM.SFO files is UTF-16 Little-Endian.)
  
  //uint16_t k_target_wide[512] = L""; // ms0:/ISO/UTSTEST_v1.00_麻雀大会.iso
  //unsigned char testtarget[256] = {0};
  //utf16_to_utf8(k_target_wide, testtarget);
  //sceIoRename(k_temptarget, testtarget);
  
  //sceIoRename("ms0:/ISO/test麻雀大会.iso", "ms0:/ISO/ok.iso");
  
  ret = k_tbl->KernelIORename((const char*)k_temptarget, (const char*)k_target);
  if( ret < 0 ) { // failed -> try default name "UMD9660.ISO"
    sprintf(k_target, "%s%s.iso", k_targetpath, "UMD9660");
    ret = k_tbl->KernelIORename((const char*)k_temptarget, (const char*)k_target);
    if( ret < 0 ) {   // failed as well
      #ifdef DEBUG
      sprintf(debugbuffer3, "renaming failed twice 0x%08x", ret); 
      #endif
      k_full_stage = 0;
      flag_dump_umd = ERROR;
      k_error = ret;
      return; //goto IdleLoop;
    }
  }
  k_full_stage = 0;
  
  /// restore drive state after dumping the USER volume
  if( k_media_format_version && k_first_lba ) // repair
    flag_patch_spock9 = UNPATCH;
  
  if( flag_read_pvd == DONE )
    memcpy(k_dump_pvd_created, pvd_VolumeCreationDateTime, sizeof(k_dump_pvd_created));
  else
    memset(k_dump_pvd_created, 0, sizeof(k_dump_pvd_created));
  flag_dump_umd = DONE;
}

static void ClearDiscInfo(void) {
  memset(k_MKI, 0, sizeof(k_MKI)); // clear array
  memset(k_PFI, 0, sizeof(k_PFI)); // clear array
  
  GAME = VIDEO = AUDIO = UPDATE = FALSE;
  
  memset(k_pvd, 0, sizeof(k_pvd));
  memset(k_pvd_titleid, 0, sizeof(k_pvd_titleid));
  memset(k_pvd_date, 0, sizeof(k_pvd_date));
  memset(k_pvd_datetime, 0, sizeof(k_pvd_datetime));
  memset(k_pvd_key, 0, sizeof(k_pvd_key));
  memset(k_pvd_cat, 0, sizeof(k_pvd_cat));
  
  memset(pvd_ApplicationUsed, 0, sizeof(pvd_ApplicationUsed));
  memset(pvd_VolumeCreationDateTime, 0, sizeof(pvd_VolumeCreationDateTime));
  
  k_discInfo.uiMediaType = 0;
  k_discInfo.uiRegionId = 0;
  
  sprintf(k_targetpath, "ms0:/ISO/");
  sprintf(k_targetname, "UMD9660");
  
  k_sectors_dumped = 0;
  k_sectors = k_first_lba = k_layer0 = k_layer1 = k_media_format_version = k_sectors_vol0 = k_sectors_vol1 = k_crc32 = -1;
      
  flag_getinfo = flag_validate = flag_read_pvd = flag_read_spk = flag_content = flag_read_pfi = flag_read_mki = flag_sfo = NOTRUN;
}
  
void Reset() {
  flag_reset = INPROGRESS;

  #ifdef DEBUG
  sprintf(debugbuffer1, "reset called");  // "reset called"
  sprintf(debugbuffer2, "reset called");
  sprintf(debugbuffer3, "reset called");
  #endif

  _sceAtaDriveReset();

  ClearDiscInfo();
  removePath("extracted");
  flag_dump_umd = flag_dump_pfi = flag_dump_mki = NOTRUN;
  flag_reset = DONE;
}

static void ResetAfterDiscRemoval(void) {
  if( spock9_user_volume_patched ) {
    flag_patch_spock9 = UNPATCH;
    PatchSpock9();
  } else {
    // Drop a USER-volume request that has not yet been applied.
    flag_patch_spock9 = NOTRUN;
  }
  FullDumpAbort();
  Reset();
  disc_removed = 0;
}
  

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
   
/** Main **/

int k_thread(void) {
   int ret;   
      
   /// Test Area ////////////////////////////
     
/* static u8 UC2_102[]  = {
 0xe4, 0x74, 0x69, 0x3f, 0xaa, 0x0d, 0x28, 0x05, 0x1d, 0x2e, 0xb6, 0x70, 0x71, 0x71, 0xcd, 0x72, 
 0x14, 0xeb, 0x41, 0xd5, 0x57, 0xaf, 0xa9, 0x23, 0x6c, 0x80, 0x2e, 0xf1, 0x50, 0xd6, 0x2d, 0x2e, 
 0xd5, 0x20, 0xa7, 0x0d, 0xf2, 0xf7, 0xb9, 0x15, 0x96, 0x42, 0x8d, 0xb6, 0xde, 0xa5, 0x44, 0x7f, 
 0x4f, 0x0a, 0x2b, 0xc9, 0x98, 0x76, 0x40, 0x86, 0x0e, 0x22, 0xee, 0x5d, 0x86, 0x08, 0x7c, 0x96, 
 0x92, 0x47, 0x0b, 0xdf, 0x59, 0xdc, 0x4c, 0x1f, 0x2e, 0x38, 0xf9, 0x2c, 0xe7, 0xb6, 0x68, 0x75, 
 0xb5, 0x9e, 0xd1, 0x0c, 0x9d, 0x84, 0xfa, 0x6a, 0x9c, 0x5e, 0x15, 0xfb, 0xfe, 0xae, 0x4c, 0xc7, 
 0x13, 0x1e, 0x83, 0x41, 0x7f, 0x74, 0x69, 0x83, 0xe0, 0xf6, 0x81, 0x24, 0xe6, 0x4a, 0x33, 0x65, 
 0x4d, 0x20, 0xc5, 0x8b, 0xba, 0x05, 0x53, 0xa6, 0x60, 0xbf, 0x7f, 0x83, 0x77, 0x3a, 0x09, 0x47, 
 0x52, 0x7d, 0xae, 0xd3, 0x0f, 0x53, 0x6a, 0x70, 0x00, 0x00, 0x00, 0x00, 0x60, 0x00, 0x00, 0x00, 
 0xd3, 0x45, 0x6e, 0x24, 0xf4, 0x4d, 0x68, 0x7e, 0x4d, 0xd5, 0xe4, 0xa3, 0x3c, 0x2b, 0x6a, 0xce, 
 0x2f, 0xa0, 0x90, 0xdc, 0xc5, 0x7d, 0x50, 0xd8, 0x4d, 0x32, 0x86, 0x57, 0x7b, 0x49, 0x79, 0xe7, 
 0xff, 0xff, 0xff, 0xff, 0x01, 0x00, 0x00, 0x80, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 
 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 
 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x21, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 
 0x2f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 
 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 
 0x4f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x0f, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x80, 
 0x1f, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x80, 0x2f, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x80, 
 0x3f, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x80, 0x4f, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x80, 
 0x0f, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x80, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x02, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x20, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x41, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x82, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x08, 0x02, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x20, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x80, 0x20, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x41, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 
 0x00, 0x82, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00
};

static u8 UC2_103[]  = {
  0x00, 0x08, 0x02, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 
  0x03, 0x20, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x06, 0x40, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 
  0x0c, 0x80, 0x20, 0x20, 0x00, 0x00, 0x00, 0x00, 0x18, 0x00, 0x41, 0x40, 0x00, 0x00, 0x00, 0x00, 
  0x30, 0x00, 0x82, 0x80, 0x00, 0x00, 0x00, 0x00, 0x61, 0x00, 0x04, 0x01, 0x01, 0x00, 0x00, 0x00, 
  0xc3, 0x00, 0x08, 0x02, 0x02, 0x00, 0x00, 0x00, 0x86, 0x01, 0x10, 0x04, 0x04, 0x00, 0x00, 0x00, 
  0x0c, 0x03, 0x20, 0x08, 0x08, 0x00, 0x00, 0x00, 0x18, 0x06, 0x40, 0x10, 0x10, 0x00, 0x00, 0x00, 
  0x30, 0x0c, 0x80, 0x20, 0x20, 0x00, 0x00, 0x00, 0x60, 0x18, 0x00, 0x41, 0x40, 0x00, 0x00, 0x00, 
  0xc0, 0x30, 0x00, 0x82, 0x80, 0x00, 0x00, 0x00, 0x80, 0x61, 0x00, 0x04, 0x01, 0x01, 0x00, 0x00, 
  0x01, 0xc3, 0x00, 0x08, 0x02, 0x02, 0x00, 0x00, 0x03, 0x86, 0x01, 0x10, 0x04, 0x04, 0x00, 0x00, 
  0x06, 0x0c, 0x03, 0x20, 0x08, 0x08, 0x00, 0x00, 0x0c, 0x18, 0x06, 0x40, 0x10, 0x10, 0x00, 0x00, 
  0x19, 0x30, 0x0c, 0x80, 0x20, 0x20, 0x00, 0x00, 0x32, 0x60, 0x18, 0x00, 0x41, 0x40, 0x00, 0x00, 
  0x64, 0xc0, 0x30, 0x00, 0x82, 0x80, 0x00, 0x00, 0xc8, 0x80, 0x61, 0x00, 0x04, 0x01, 0x01, 0x00, 
  0x91, 0x01, 0xc3, 0x00, 0x08, 0x02, 0x02, 0x00, 0x23, 0x03, 0x86, 0x01, 0x10, 0x04, 0x04, 0x00, 
  0x46, 0x06, 0x0c, 0x03, 0x20, 0x08, 0x08, 0x00, 0x8c, 0x0c, 0x18, 0x06, 0x40, 0x10, 0x10, 0x00, 
  0x19, 0x19, 0x30, 0x0c, 0x80, 0x20, 0x20, 0x00, 0x32, 0x32, 0x60, 0x18, 0x00, 0x41, 0x40, 0x00, 
  0x65, 0x64, 0xc0, 0x30, 0x00, 0x82, 0x80, 0x00, 0xca, 0xc8, 0x80, 0x61, 0x00, 0x04, 0x01, 0x01, 
  0x94, 0x91, 0x01, 0xc3, 0x00, 0x08, 0x02, 0x02, 0x29, 0x23, 0x03, 0x86, 0x01, 0x10, 0x04, 0x04, 
  0x52, 0x46, 0x06, 0x0c, 0x03, 0x20, 0x08, 0x08, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 
  0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x97, 0x98, 0xb6, 0x2c, 0x8f, 0xb1, 0xe2, 0xe7, 0xf0, 0x9c, 0x6a, 0x0e, 0xda, 0xa0, 0xd6, 0xd2, 
  0xe4, 0x54, 0x86, 0xe9, 0x74, 0xf3, 0xab, 0xc1, 0x7e, 0xab, 0x15, 0xc0, 0x1e, 0x73, 0x86, 0x9c, 
  0xab, 0xa3, 0x8d, 0x3b, 0x01, 0xe4, 0xf5, 0xd6, 0xc4, 0x33, 0xdb, 0x11, 0x4b, 0xfa, 0xbd, 0xd6, 
  0x96, 0x89, 0x57, 0x61, 0x52, 0x54, 0xf0, 0x66, 0xec, 0x5c, 0xb1, 0xfb, 0x4c, 0x87, 0x2b, 0xec, 
  0x88, 0xa1, 0xb2, 0xe3, 0x0a, 0xb4, 0xad, 0xac, 0x80, 0xeb, 0xd5, 0xdf, 0x1a, 0xf1, 0x2a, 0x62, 
  0x42, 0x09, 0xf9, 0x6a, 0x80, 0x03, 0xdf, 0xf1, 0x56, 0x02, 0x9c, 0x8c, 0x38, 0xc3, 0x5c, 0x34, 
  0x8b, 0x72, 0x00, 0x24, 0x26, 0xda, 0xaf, 0x0e, 0x0f, 0x6b, 0x99, 0x74, 0x3f, 0x4c, 0x85, 0xc9, 
  0x7a, 0xb4, 0x47, 0xfe, 0x61, 0x96, 0x94, 0xfd, 0x57, 0x57, 0xef, 0x6c, 0x9d, 0x3d, 0x50, 0x12, 
  0x65, 0x75, 0x87, 0x2c, 0xa8, 0x82, 0xc1, 0x7f, 0xd8, 0x98, 0xb9, 0xa1, 0xaa, 0xc3, 0x19, 0xc9, 
  0x6f, 0x2e, 0x02, 0x85, 0x3d, 0x89, 0x8c, 0x14, 0x6c, 0xe3, 0x26, 0xfb, 0x1a, 0x00, 0x9d, 0x1a, 
  0xc2, 0x08, 0x53, 0x2b, 0xed, 0x91, 0x89, 0x04, 0xf7, 0xb4, 0x4d, 0xa7, 0x44, 0x52, 0x88, 0x4f, 
  0xc9, 0x7b, 0x7b, 0x4c, 0xbd, 0xe7, 0xd9, 0xef, 0x76, 0x78, 0xbd, 0x35, 0x20, 0x81, 0xf0, 0xab
};
static u8 UC2_104[]  = {
  0xf6, 0xaa, 0xe0, 0x65, 0xba, 0xef, 0xaa, 0x48, 0x87, 0xeb, 0xb4, 0x0b, 0x08, 0x71, 0xb2, 0xdc, 
  0x76, 0xa9, 0x2c, 0x5e, 0xb8, 0xeb, 0x53, 0xf9, 0x57, 0x28, 0x0a, 0xc0, 0x3f, 0x19, 0x87, 0x6f, 
  0x97, 0x2d, 0x61, 0x12, 0x01, 0x35, 0xc2, 0x63, 0xae, 0x8d, 0xd6, 0xe7, 0x7a, 0xb1, 0x7d, 0x79, 
  0xcf, 0xf9, 0x4f, 0xa4, 0x66, 0xa9, 0xc1, 0x99, 0x96, 0x7b, 0x73, 0xbf, 0xf4, 0xd8, 0x20, 0xcf, 
  0xae, 0xdb, 0x26, 0x81, 0xeb, 0x15, 0x2a, 0xf0, 0x5e, 0x69, 0xa7, 0x2d, 0x00, 0x61, 0xc4, 0x62, 
  0xb8, 0x2e, 0x2a, 0xd9, 0x08, 0xf3, 0xef, 0x93, 0xe4, 0xc6, 0x4a, 0x3e, 0x77, 0x1c, 0xb3, 0xd4, 
  0x53, 0xbe, 0x4f, 0x86, 0x80, 0xcb, 0x5f, 0x6d, 0x14, 0x2d, 0x01, 0x16, 0x9b, 0xfc, 0x1d, 0xed, 
  0xbc, 0x7e, 0xfa, 0xf9, 0x8a, 0xb1, 0x0b, 0x28, 0x52, 0x92, 0xf8, 0xed, 0x21, 0x5a, 0xf5, 0x37, 
  0xd5, 0x63, 0x5d, 0xd3, 0xb0, 0x36, 0x16, 0xb5, 0x9c, 0xb5, 0xfe, 0x7a, 0x73, 0x57, 0xfb, 0x5a, 
  0x63, 0x99, 0xdd, 0x8f, 0x6a, 0x57, 0x32, 0x80, 0xcf, 0x6d, 0x4d, 0x14, 0xe7, 0xa8, 0xc2, 0x2a, 
  0x45, 0x9d, 0x25, 0x99, 0x58, 0x3a, 0x31, 0x38, 0x99, 0x6b, 0xde, 0x6d, 0x32, 0xea, 0xd4, 0x16, 
  0x5a, 0x5c, 0x9e, 0x98, 0x68, 0xb1, 0x30, 0x9a, 0xe4, 0x70, 0x45, 0xd3, 0x3c, 0xb9, 0x72, 0x35, 
  0x2f, 0x78, 0xc4, 0xa5, 0x06, 0x20, 0x5f, 0x95, 0x63, 0x6e, 0xd7, 0x26, 0x17, 0x8a, 0x3b, 0x83, 
  0x17, 0x56, 0x11, 0x7b, 0x16, 0xc7, 0x1f, 0xa0, 0x55, 0xd6, 0x3b, 0xe3, 0xce, 0x0b, 0x93, 0x9a, 
  0x0b, 0x23, 0xe7, 0xd9, 0xf5, 0x83, 0xbf, 0x60, 0x26, 0xbc, 0xfa, 0x7a, 0xbc, 0x3e, 0x9e, 0x48, 
  0x09, 0xba, 0xe7, 0xa3, 0x7b, 0x90, 0x1f, 0xfc, 0x56, 0xdd, 0x74, 0x5b, 0x61, 0x30, 0xab, 0xe5, 
  0x09, 0x8e, 0x16, 0xbe, 0x39, 0x32, 0xfe, 0x17, 0x7a, 0x3c, 0x9a, 0xf7, 0xb2, 0x0c, 0x6f, 0x68, 
  0xb7, 0x19, 0xde, 0x95, 0x77, 0xe4, 0xfb, 0xc9, 0x5f, 0x09, 0x60, 0xa4, 0x04, 0xd3, 0x1d, 0x78, 
  0x0b, 0x0e, 0x0d, 0x4a, 0x10, 0xeb, 0x80, 0x14, 0xa6, 0xfc, 0xae, 0x53, 0x26, 0x9e, 0x5e, 0x31, 
  0xa6, 0x5f, 0xcb, 0x05, 0x0b, 0x54, 0x35, 0x4c, 0x5a, 0x01, 0x2b, 0x6f, 0x49, 0x71, 0x87, 0x12, 
  0x03, 0x9f, 0x6d, 0xb2, 0x0a, 0x08, 0x2e, 0x1e, 0x71, 0xdd, 0x2d, 0xfa, 0x64, 0x5b, 0xcf, 0x24, 
  0x5b, 0x43, 0x6f, 0xc9, 0xad, 0x10, 0x25, 0xc2, 0x4a, 0xe9, 0xf2, 0x0c, 0x1d, 0x84, 0x4c, 0xdd, 
  0x57, 0x42, 0x25, 0x71, 0xbd, 0x37, 0x54, 0xc4, 0xcf, 0x43, 0x54, 0x21, 0xf2, 0xb5, 0x0a, 0x28, 
  0x64, 0xf7, 0x83, 0x58, 0x3b, 0xe4, 0xd1, 0x3f, 0xec, 0x7d, 0xdc, 0x79, 0xb5, 0xec, 0xd1, 0x19, 
  0x44, 0x2a, 0x1b, 0x4f, 0xcb, 0x7e, 0x00, 0xd4, 0xb8, 0x95, 0xf6, 0x40, 0x53, 0xbe, 0x5a, 0x29, 
  0x1e, 0xe4, 0x8a, 0x63, 0xac, 0x22, 0xab, 0x47, 0xd8, 0xb7, 0x81, 0xcc, 0x96, 0x09, 0xdb, 0xa5, 
  0x3e, 0xf2, 0x73, 0xf8, 0x2e, 0xbc, 0x6f, 0x8c, 0x1a, 0x13, 0x24, 0x97, 0xcf, 0x0c, 0xbc, 0x4b, 
  0x86, 0xcf, 0x12, 0x65, 0xfa, 0x1f, 0x9a, 0xc9, 0xe4, 0xab, 0x23, 0xd7, 0xcf, 0x36, 0x7e, 0x7e, 
  0xda, 0x73, 0xf0, 0xce, 0x8c, 0x4f, 0xe8, 0xbe, 0xaf, 0xc1, 0x4c, 0xe6, 0x5a, 0xbc, 0xb9, 0x39, 
  0xa7, 0xb6, 0xcc, 0x83, 0x1d, 0x02, 0x2a, 0xe1, 0xa7, 0x73, 0x25, 0x7a, 0xab, 0xa0, 0x15, 0x85, 
  0xd6, 0xc0, 0xd4, 0xe0, 0x7e, 0x68, 0xed, 0xdf, 0x82, 0x43, 0xb2, 0x91, 0x89, 0x98, 0xf8, 0xb3, 
  0x44, 0x08, 0x1a, 0xd7, 0x17, 0xca, 0x2b, 0x74, 0x4f, 0xa2, 0xfe, 0xbb, 0x8f, 0xbb, 0x98, 0xfb
};

static u8 UC2_105[]  = {
  0x95, 0x35, 0x05, 0x8d, 0x1c, 0x8e, 0xd5, 0x2f, 0x65, 0x39, 0xf8, 0xb6, 0xe9, 0x1c, 0x27, 0x85, 
  0x10, 0x67, 0x76, 0x52, 0x87, 0xe3, 0xd4, 0x72, 0x6d, 0x9c, 0x82, 0xa5, 0x23, 0x44, 0xa8, 0x0b, 
  0x2d, 0x8e, 0xa7, 0x24, 0xab, 0xed, 0xc5, 0x6a, 0x2a, 0xd2, 0x6c, 0x99, 0x23, 0x61, 0x7a, 0x93, 
  0xbf, 0xc7, 0x0c, 0x43, 0xef, 0xd1, 0xd8, 0xb4, 0x5f, 0x00, 0x02, 0x97, 0x32, 0x46, 0x68, 0x96, 
  0xc1, 0x79, 0xb0, 0xe8, 0xfb, 0x23, 0xb0, 0x73, 0x8d, 0xa4, 0xf4, 0x42, 0x8c, 0x13, 0x55, 0xfe, 
  0x3a, 0x5a, 0x5c, 0x7b, 0x1f, 0xa7, 0xa3, 0x52, 0x4c, 0xcd, 0x08, 0xad, 0xa6, 0x94, 0x6f, 0x9c, 
  0xbf, 0x75, 0x21, 0xb0, 0xa0, 0x46, 0xe1, 0x70, 0x5a, 0xda, 0x6d, 0x2d, 0x80, 0xd9, 0xa2, 0x5f, 
  0x3d, 0xba, 0x79, 0x86, 0x1f, 0xdb, 0xf6, 0x81, 0x02, 0x3d, 0x53, 0x59, 0x4f, 0x3a, 0xea, 0xfa, 
  0xea, 0x4e, 0xa9, 0xcc, 0xcb, 0xd6, 0xde, 0x97, 0xb2, 0xd1, 0x28, 0x47, 0x56, 0xd8, 0x64, 0xe4, 
  0xc6, 0x2b, 0xde, 0x76, 0x3e, 0xe3, 0x51, 0x0f, 0x11, 0xa4, 0x3e, 0x7d, 0xfd, 0xf6, 0x1b, 0x48, 
  0xad, 0x07, 0xdc, 0x33, 0x6a, 0x6c, 0x12, 0x5a, 0x1e, 0x8b, 0xc6, 0xb7, 0x02, 0xfe, 0xfb, 0xe9, 
  0xff, 0x0f, 0x6b, 0x7b, 0xbf, 0xec, 0x21, 0xaf, 0x0a, 0xa1, 0xa3, 0x91, 0xd4, 0x8b, 0xb1, 0x81, 
  0xc0, 0x8e, 0x4c, 0x08, 0x5c, 0x76, 0x89, 0x4a, 0xd4, 0x85, 0xae, 0x0e, 0x82, 0xbf, 0x23, 0x1f, 
  0xf7, 0xf1, 0x7c, 0xb1, 0x0c, 0x7c, 0x20, 0x99, 0x2e, 0x87, 0x8c, 0xf0, 0x1a, 0x32, 0x1e, 0x09, 
  0x2b, 0x3d, 0x0c, 0x24, 0xef, 0x2f, 0xaa, 0xb9, 0x23, 0x90, 0x09, 0xdb, 0x99, 0xc6, 0xf4, 0x40, 
  0xbf, 0x20, 0xa5, 0x09, 0x50, 0xae, 0x40, 0x6f, 0x3f, 0x19, 0x2d, 0x7d, 0x2f, 0x83, 0x71, 0x25, 
  0xab, 0xc5, 0xc0, 0xc7, 0xd1, 0x74, 0x6a, 0x95, 0xd5, 0x6d, 0xe9, 0x6c, 0x35, 0xd9, 0x2b, 0x68, 
  0x3f, 0x17, 0xac, 0xa9, 0x2a, 0x77, 0x4b, 0x5b, 0xc7, 0x76, 0xeb, 0xcc, 0xc9, 0x5c, 0xa7, 0x92, 
  0xbf, 0xed, 0x6c, 0x15, 0xe8, 0x0a, 0xc6, 0xb6, 0xb3, 0x46, 0x9e, 0x8f, 0xf8, 0x94, 0x04, 0x67, 
  0x9d, 0xca, 0xa2, 0xf6, 0x84, 0x2a, 0x2e, 0x41, 0x42, 0xc0, 0x55, 0x57, 0x01, 0xcb, 0x5e, 0xb4, 
  0x5e, 0x74, 0x76, 0x08, 0x89, 0xec, 0x36, 0x44, 0xc5, 0x07, 0x54, 0x28, 0xdc, 0x5d, 0x40, 0x6b, 
  0xac, 0xc0, 0x73, 0xc2, 0xf9, 0x9e, 0xb5, 0x12, 0xda, 0x9f, 0x5f, 0xa7, 0xeb, 0x0b, 0x09, 0x86, 
  0x36, 0x69, 0xd7, 0x63, 0x68, 0xbb, 0x66, 0x94, 0xea, 0x2f, 0x0c, 0x1f, 0x8e, 0x2e, 0x5a, 0x58, 
  0xb1, 0x3e, 0x26, 0xd0, 0x10, 0x42, 0x64, 0x01, 0x03, 0x68, 0x30, 0xda, 0xb1, 0xac, 0x8c, 0xd2, 
  0xc7, 0x45, 0xb2, 0x2c, 0x3b, 0xde, 0x86, 0x0c, 0x16, 0xf8, 0x5d, 0x3f, 0xe8, 0x7c, 0xfc, 0xc3, 
  0xd8, 0xb9, 0xf1, 0x99, 0x2f, 0x09, 0x51, 0x41, 0x48, 0xc8, 0xea, 0xbc, 0x33, 0x89, 0xf3, 0x9a, 
  0x37, 0x7b, 0x41, 0x80, 0x8d, 0xc1, 0x4c, 0xdd, 0xe6, 0x1f, 0xf6, 0xcf, 0x7a, 0x6d, 0x47, 0xdd, 
  0x3e, 0x3e, 0x13, 0x77, 0xa8, 0xba, 0x57, 0xc3, 0xfc, 0x55, 0x31, 0x25, 0x4b, 0xba, 0x54, 0xdc, 
  0x76, 0x73, 0xae, 0xd1, 0xda, 0x7b, 0xfc, 0x4e, 0x6e, 0xbd, 0xca, 0x97, 0xd9, 0x13, 0x80, 0x1d, 
  0x1d, 0x1e, 0x00, 0xa1, 0x55, 0x96, 0x8d, 0x39, 0xb0, 0x87, 0x12, 0xa4, 0xcd, 0xbd, 0xfa, 0x4b, 
  0x37, 0x75, 0xc8, 0x55, 0xa3, 0x70, 0x0f, 0x86, 0x95, 0x61, 0x40, 0xf8, 0xcf, 0xd6, 0xf9, 0x2d, 
  0xda, 0x5b, 0xd6, 0x89, 0x36, 0x9e, 0x51, 0xf5, 0x24, 0x3f, 0xd6, 0x23, 0xf5, 0x72, 0x72, 0x70
};

static u8 UC2_106[]  = {
  0xd2, 0x2f, 0xac, 0x97, 0xa3, 0xd9, 0x2e, 0x72, 0x1a, 0xe3, 0xb8, 0x13, 0xdc, 0x72, 0x43, 0xd5, 
  0x97, 0x98, 0xb6, 0x2c, 0x8f, 0xb1, 0xe2, 0xe7, 0xf0, 0x9c, 0x6a, 0x0e, 0xda, 0xa0, 0xd6, 0xd2, 
  0x97, 0x98, 0xb6, 0x2c, 0x8f, 0xb1, 0xe2, 0xe7, 0xf0, 0x9c, 0x6a, 0x0e, 0xda, 0xa0, 0xd6, 0xd2, 
  0xdc, 0xae, 0x1f, 0x16, 0x98, 0xc9, 0x27, 0x74, 0x61, 0x12, 0x92, 0x2d, 0xa7, 0xab, 0xa1, 0x53, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

   int (*_sceIdStorageReadLeaf_orig)(u16, void*) = NULL;   
   int _sceIdStorageReadLeaf_patched(u16 leaf, void* buf) {
      if( leaf == 0x102 ) {
         memcpy(buf, UC2_102, 512); // manually copy custom to destination buffer
         return 0;
      } else if( leaf == 0x103 ) {
         memcpy(buf, UC2_103, 512); // manually copy custom to destination buffer
         return 0;
      } else if( leaf == 0x104 ) {
         memcpy(buf, UC2_104, 512); // manually copy custom to destination buffer
         return 0;
      } else if( leaf == 0x105 ) {
         memcpy(buf, UC2_105, 512); // manually copy custom to destination buffer
         return 0;
      } else if( leaf == 0x106 ) {
         memcpy(buf, UC2_106, 512); // manually copy custom to destination buffer
         return 0;
      } 
      return _sceIdStorageReadLeaf_orig(leaf, buf); // passthrough otherwise
   }  
   
   if( _sceIdStorageReadLeaf != NULL ) {
    //HIJACK_FUNCTION(_sceIdStorageReadLeaf, _sceIdStorageReadLeaf_patched, _sceIdStorageReadLeaf);
    static FunctionPatchData patch_data;
    pspXploitHijackFunction(k_tbl, &patch_data, _sceIdStorageReadLeaf, _sceIdStorageReadLeaf_patched, &_sceIdStorageReadLeaf_orig);
   }
   */
   
   //////////////////
   
   /*
   static void* umd_buf = NULL;
   
   int (*_sceIdStorageLookup_orig)(u16, u32, void*, u32) = NULL;
   int _sceIdStorageLookup_patched(u16 key, u32 offset, void *buf, u32 len){
     if (offset == 0 && key == 0x102) { // obtain buffer where UMD keys are stored in umdman.prx
         umd_buf = buf;
     } 
    return _sceIdStorageLookup_orig(key, offset, buf, len); // passthrough
   }
   
   if( _sceIdStorageLookup != NULL ) {
    static FunctionPatchData patch_data;
    pspXploitHijackFunction(k_tbl, &patch_data, _sceIdStorageLookup, _sceIdStorageLookup_patched, &_sceIdStorageLookup_orig);
   }
   
    ...
   
   */
   
   ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

   /// patch Umd Manager to allow UMD's to be read in OFW
   u32 addr = pspXploitFindTextAddrByName("sceUmdMan_driver");
   
   if(addr && _lw(addr + 0x195dc) != 0x20) {
      _sw(1, addr + 0x19928);
      _sw(0x20, addr + 0x195dc);
   }

   /// psp model
   k_model = _sceKernelGetModel(); 
   
   if(k_model == 4 || k_model == 5) // PSPGo
      return -1;
   
   
   /// tachyon
   k_tachyon = _sceSysregGetTachyonVersion();
   
   /// baryon
   _sceSysconGetBaryonVersion(&k_baryon);

   if(k_tachyon == 0x00F00000 && k_baryon == 0) // PSPemu
      return -1;
   
   
   /// spock
   _sceSysregAtaBusClockEnable(); // init spock
   _sceKernelDelayThread(1000);
   *(int *)k_spock = *(u32 *)0xBDF00004; // spock
   k_revid = *(u32 *)0xBD600000; // Ata Ahb Revision Id 
   k_devstat = *(u32 *)0xBD60004C; // Ata Ahb Device Status
   k_mgrhwver = ((*(int*)0xBE100098) << 16) | ((*(int*)0xBE100030)& 0xFFFF); // Mgr Hw Version
      

   /// region (productcode actually)
   u8 region[3];
   memset(region, 0, sizeof(region));
   ret = _sceIdStorageLookup(0x100, 0x3D, &region, 1);
   k_region_psp = (int)region[0];


   /// idstorage DKI
   u8 DKI[512];
   memset(DKI, 0, sizeof(DKI));
   ret = _sceIdStorageLookup(0x102, 0xB0, &DKI, 0x150); // alternatively _sceIdStorageReadLeaf(0x0102, leafbuf);
   memcpy(k_DKI, &DKI, 0x150);
   
   
   /// UMD Drive Info
   ATAPI_INQURIY ai;
   u8 param[4] = {0, 0, 0x38, 0};
   ret = _sceUmdExecInquiryCmd(_sceUmdManGetUmdDrive(0), (int*)param, (int*)&ai);
   if (ret >= 0) {
      strncpy(k_umdvid, ai.vendor_id, 8); // normally "SCEI"
      strncpy(k_umdpid, ai.product_id, 16); // normally "UMD ROM DRIVE" (on DTP e.g: "DVD-ROM SR-8589")
      //if( ai.product_id[0] == 'D' ) flag_dvdrive = 1;
      strncpy(k_umdfw, ai.sony_spec, 0x14); // len of 5 for "A.XYZ" only (eg: "1.240ANov10 ,2006") (on DTP: "PP 11/04/04")
   } else sprintf(k_umdfw, "-");
   
   
   /// Lepton Version (alternative)
   char* lpn_ver =  _sceUmdManLPNGetVersion(); // returns nothing on DTP in DVD mode
   if( lpn_ver != NULL && lpn_ver[0] ) {
      sprintf(k_umdfw, "%s", lpn_ver); // full string (overwrite)
      sprintf(k_lpnver, "%5.5s", lpn_ver); // version only
   }
   
   
   /// change directory to where eboot loaded (for later)
   k_tbl->KernelIOChdir(app_path);
   
   
   /// remove old extracted files
   removePath("extracted"); 

 
   // // // // // // // // // // // // // // // // // //    
   
   while(1) {
      if( flag_exit ) break;

      unsigned int resume = umd_resume_generation;
      if( umd_suspending ) {
        _sceKernelDelayThread(1000);
        continue;
      }

      // These requests only save existing metadata to the Memory Stick.
      if( flag_dump_pvd == START ) DumpPVD();
      if( flag_dump_pfi == START ) DumpPfi(0);
      if( flag_dump_mki == START ) DumpMki(0);

      if( umd_resume_done != resume ) {
        if( umd_resume_request == resume ) {
          // A running dump or a pending volume swap still owns the disc metadata.
          if( flag_dump_umd != START && flag_dump_umd != INPROGRESS &&
              flag_dump_umd != DONE && k_full_stage != 2 )
            ClearDiscInfo();
          flag_reset = DONE;
          umd_resume_done = resume;
        }
        _sceKernelDelayThread(1000);
        continue;
      }

      if( !umd_suspending && umd_resume_generation == resume ) {
        if( disc_removed ) ResetAfterDiscRemoval();
        else if( flag_patch_spock9 == UNPATCH ) PatchSpock9();
        else if( flag_reset == START ) Reset();
        else if( flag_getinfo == START ) GetDiscInfo();
        else if( flag_validate == START ) ValidateUMD();
        else if( flag_read_mki == START ) ReadMki();
        else if( flag_read_pfi == START ) ReadPfi();
        else if( flag_read_pvd == START ) ReadPVD();
        else if( flag_read_spk == START ) ReadSpock45();
        else if( flag_content == START ) GetContent();
        else if( flag_dump_umd == START ) DumpDisc();
        else if( flag_patch_spock9 == START || flag_patch_spock9 == PATCH ) PatchSpock9();
      }
      _sceKernelDelayThread(1000); // wait
   }
   
   // // // // // // // // // // // // // // // // // //
   
   _sceKernelDelayThread(1*1000*1000);
   _sceKernelExitDeleteThread(0);
   
   return 0;
}
   
void k_main() {
   int k1 = pspSdkSetK1(0);
   /*int userlevel =*/ pspXploitSetUserLevel(8);

   pspXploitRepairKernel();
   pspXploitScanKernelFunctions(k_tbl);
   
   /// /// functions to find (module, library, nid) /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// 
    
   //char*kernel_utils_mod = (pspXploitFindTextAddrByName("sceKernelUtils") == 0) ? "sceSystemMemoryManager" : "sceKernelUtils";
   char*sysreg_mod = (pspXploitFindTextAddrByName("sceLowIO_Driver") == 0) ? "sceSYSREG_Driver" : "sceLowIO_Driver";
   _sceKernelDelayThread = pspXploitFindFunction("sceThreadManager", "ThreadManForUser", 0xCEADEB47);
   _sceKernelExitDeleteThread = pspXploitFindFunction("sceThreadManager", "ThreadManForUser", 0x809CE29B);
   _sceKernelGetModel = pspXploitFindFunction("sceSystemMemoryManager", "SysMemForKernel", 0x07C586A1); /*0x6373995D*/
   _sceSysconGetBaryonVersion = pspXploitFindFunction("sceSYSCON_Driver", "sceSyscon_driver", 0x7EC5A957);
   _sceSysregGetTachyonVersion = pspXploitFindFunction(sysreg_mod, "sceSysreg_driver", 0xE2A5D1EE);
   _sceIdStorageLookup = pspXploitFindFunction("sceIdStorage_Service", "sceIdStorage_driver", 0x6FE062D1);
   _sceIdStorageReadLeaf = pspXploitFindFunction("sceIdStorage_Service", "sceIdStorage_driver", 0xEB00C509);
   _sceSysregAtaBusClockEnable = pspXploitFindFunction(sysreg_mod, "sceSysreg_driver", 0x16909002);
   _sceUmdManGetUmdDrive = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0x47E2B6D8);
   _sceUmdExecInquiryCmd = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0x1B19A313); // or 0xE779ECEF,sceUmdManGetInquiry ?
   //_sceKernelDcacheInvalidateRange = pspXploitFindFunction(kernel_utils_mod, "UtilsForKernel", 0xBFA98062);   
   //_vshChkregCheckRegion = pspXploitFindFunction("sceVshBridge_Driver", "sceVshBridge", 0x5C2983C2); // usermode only?
   //_sceUmdManValidateUmd = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0x32fb5bb9); // test
   _sceAtaDriveReset = pspXploitFindFunction("sceATA_ATAPI_driver", "sceAta_driver", 0xEE230A74);
   _sceUmdExecReadMKICmd = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0x6D17FD57);
   _sceUmdManSPKGetMKI = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xFB74B6E9);
   //_sceUmdManGetDiscInfo = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0x78287331);
   _sceUmdManGetDiscInfo4VSH = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xb8dc7b48);
   //_sceUmdManActivate = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xCB794884);
   _sceUmdExecReadUMDStructureCmd = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0x406e8f99);
   //_sceUmdExecReadDiscInfoCmd = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xF861E69B);
   _sceUmdExecRead10Cmd = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xE3716915);
   //_sceUmdManGetUmdDiscInfo = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xd1478023);
   _sceUmdExecReadCapacityCmd = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xcc40bed8);
   _sceUmdManGetIntrStateFlag = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0x4FB913A3);
   //_sceUmdManInit = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xda67b566);
   _sceUmdManSetEnableReadAhead = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0x43894a44);
   //_sceUmdManSPKRestart = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xed53d164);
   //_sceUmdManSPKStartStep1 = _sceUmdExecRead10Cmd - 0x45E8;
   //_sceUmdManSPKStartStep2 = _sceUmdExecRead10Cmd - 0x4564;
   _sceUmdManSPKStartStep3 = _sceUmdExecRead10Cmd - 0x44B4;
   _sceUmdManSPKStartStep5 = _sceUmdExecRead10Cmd - 0x420C;
   //_sceUmdManEntry = _sceUmdExecRead10Cmd - 0x15D0;
   //_sceUmdManUMDTaskHandler = _sceUmdExecRead10Cmd + 0x68E8;
   //_sceUmdManTaskEnqueue = _sceUmdExecRead10Cmd + 0x7838;
   //_sceUmdManGetErrorStatus = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0x40be225b);
   //_sceUmdManLeptonReset = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xd29d7ff4);
   //_get_spock1_inbuf =  _sceUmdExecRead10Cmd - 0x412C;
   //_get_spock1_outbuf = _sceUmdExecRead10Cmd - 0x4120;
   _get_spock4_outbuf = _sceUmdExecRead10Cmd - 0x40FC;
   _get_spock5_outbuf = _sceUmdExecRead10Cmd - 0x40F0;
   _get_first_lba_of_volume = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xf31d8208);
   _sceUmdManGetFmtVersion = pspXploitFindFunction("sceUmdMan_driver", "sceUmdMan_driver", 0xf5b8ed7b);
   _sceKernelApplicationType = pspXploitFindFunction("sceModuleManager", "InitForKernel", 0x7233B5BC);
   _sceKernelDcacheWritebackInvalidateRange = pspXploitFindFunction("sceSystemMemoryManager", "UtilsForKernel", 0x34B9FA9E);
   
   _sceUmdManLPNGetVersion = _sceUmdExecRead10Cmd + 0x22D8; // 66x
   
   /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// 
      
   // _sceUmdCheckMedium = pspXploitFindImportUserRam("sceUmdUser", 0x46ebb729); 
   
   /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// /// 
   
   
   /// SOME error checking for startup checks
   if( _sceUmdExecRead10Cmd == NULL || _sceUmdManGetDiscInfo4VSH == NULL || _sceUmdManSPKGetMKI == NULL || _sceKernelDelayThread == NULL || _sceAtaDriveReset == NULL ) {
      flag_init = ERROR;
   } else flag_init = DONE;
   
   
   /// start thread
   SceUID kthreadID = k_tbl->KernelCreateThread("umdtool_kthread", (void*)KERNELIFY(&k_thread), 1, 0x20000, PSP_THREAD_ATTR_VFPU, NULL);
   if (kthreadID >= 0){
      k_tbl->KernelStartThread(kthreadID, 0, NULL);
      //k_tbl->waitThreadEnd(kthreadID, NULL); // keep it running
   }

   pspXploitSetUserLevel(4);
   pspSdkSetK1(k1);
}
