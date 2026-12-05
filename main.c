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
 
#include <pspsdk.h>
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspsuspend.h>
#include <psppower.h>
#include <pspreg.h>
#include <psprtc.h>
#include <psputils.h>
#include <psputility_sysparam.h>
#include <pspgu.h>
#include <pspgum.h>
#include <stdlib.h>
#include <wchar.h>
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#include <stdarg.h>
#include <malloc.h>
#include <pspumd.h>
#include <pspmscm.h>

#include <vlf.h>
#include <main.h>

#include "lib/libpspexploit.h"

//#define DEBUG

extern char app_path[]; // crt0.c
extern void k_main(); // kernel.c
extern int GAME, VIDEO, AUDIO, UPDATE;
extern int k_model, k_region_psp, k_region, k_media, k_tachyon, k_baryon, k_revid, k_devstat, k_mgrhwver, k_error, k_test;
extern volatile int k_sectors_dumped, k_dump_total_sectors;
extern int k_sectors, k_layer0, k_layer1, k_first_lba, k_media_format_version, k_sectors_vol0, k_sectors_vol1, k_full_stage;
extern char k_spock[], k_lpnver[], k_umdfw[], k_umdpid[], k_umdvid[];
extern unsigned char k_DKI[], k_MKI[], k_PFI[], k_spk1[], k_spk4[], k_spk5[];
extern char k_targetpath[], k_targetname[], k_target[], k_temptarget[], k_metadata_dump_path[];
extern unsigned char k_dump_pvd_created[17], k_dump_log_pvd[2][2048];
extern void CaptureDumpLogPvd(void);
extern char k_pvd[], k_pvd_date[], k_pvd_datetime[], k_pvd_titleid[], k_pvd_key[], k_pvd_cat[];
extern unsigned k_crc32;

#define DUMP_FULL (dump_preservation && k_media_format_version)
#define DUMP_SUFFIX (DUMP_FULL ? "" : (k_media_format_version ? (k_first_lba ? "_USER" : "_SYSTEM") : ""))

int selitem, STATUS_UMD = 0, STATUS_MST = 0, CONTENT = 0;
int dump_preservation = 0; // preservation mode (full disc image)
int mode = MENU_MAIN;
char swapbuffer[256];
char textbuffer1[256];
char textbuffer2[256];

#ifdef DEBUG
char debugbuffer1[256];
char debugbuffer2[256];
char debugbuffer3[256];
#endif 

char buffer[256] = "Lorem";
uint16_t widebuffer[512] = L"Ipsum";

char u_title[256] = "", u_id[16] = "", u_version[8] = "";

int flag_musicvideo = 0; // not used in kernel.c
int flag_init = 0, flag_prepare = 0, flag_validate = 0, flag_getinfo = 0, flag_read_pvd = 0, flag_read_spk = 0, flag_content = 0, flag_read_pfi = 0, flag_dump_pvd = 0, flag_read_mki = 0, flag_exit = 0, flag_sfo = 0; // used in kernel.c

int background = -1; // current vlf background color (01-12.bmp / 13-27.bmp)

int media_page = 0; // Game, Video, Audio or Update page
int mki_page = 0;   // MKI
int media_mode = 0; // icon + title or SFO view

int summary_status = 0; // summary page entered with this status (used for detecting if refresh needed)

static char dump_log_path[1024];
static char dump_log_text[64 * 1024];
static int dump_log_multi_volume;
static const struct {
   const char *type;
   const char *disc_path;
} dump_sfo_files[] = {
   { "GAME", "/PSP_GAME/PARAM.SFO" },
   { "VIDEO", "/UMD_VIDEO/PARAM.SFO" },
   { "AUDIO", "/UMD_AUDIO/PARAM.SFO" },
   { "UPDATE", "/PSP_GAME/SYSDIR/UPDATE/PARAM.SFO" }
};
static struct {
   size_t length;
   unsigned char data[8192];
} dump_sfo[sizeof(dump_sfo_files) / sizeof(dump_sfo_files[0])];
static int dump_log_length;
static u64 dump_started_at;
static char dump_output_path[1024];
static int dump_bar_hidden, dump_bar_can_move;
static float dump_bar_x[2];
static int dump_show_details, dump_view_changed;
static struct {
   u64 next_detail_refresh, next_free_check;
   u64 sample_at, bytes_per_second, free_bytes;
   int sample_sectors, free_available, target_known;
} dump_progress;
volatile int flag_dump_umd, flag_dump_pfi, flag_dump_mki;
volatile int flag_reset, flag_patch_spock9, disc_removed;
static int metadata_dialog_page, metadata_dialog_has_storage;
static int SaveDumpLog(void);
extern int CaptureSwapDiscFingerprint(void);
extern int SwapDiscFingerprintMatches(void);
extern volatile int umd_suspending;
extern volatile unsigned int umd_resume_generation;
volatile unsigned int umd_resume_request, umd_resume_done;
static VlfShadowedPicture triangle_action_icon;
static int triangle_action_text_index;
static int (*triangle_action_handler)(void *);


/////////////////////////////////////////////////////////////////////////////

PSP_MODULE_INFO("UMDTool", 0, 1, 2); // string name, int user_or_kernel, int version_major, int version_minor
PSP_MAIN_THREAD_ATTR(0);


/** Helper Functions **/

void SetWaitIcon(int status) {
   if( waiticon != NULL ) // OFF
      waiticon = (VlfShadowedPicture)vlfGuiRemoveShadowedPicture(waiticon);
   
   if( status ) // ON
      waiticon = vlfGuiAddWaitIcon();
}

char *PrintHumanReadable(u64 size) { // double precision conflicts with vlflibc -> INCLUDE -lgcc
   static char buff[16] = "";
   double double_size = (double)size;
   int i = 0;
   static char *units[] = { "B", "KB", "MB", "GB", "TB", "PB", "EB", "ZB", "YB" };
   while (double_size >= 1024.0) {
      double_size /= 1024.0;
      i++;
   }
   sprintf(buff, "%.*f %s", (i == 0) ? 0 : 2, double_size, units[i]);
   return buff;
}
   
static int ReadMemoryStickFreeSpace(u64 *bytes) {
  
   typedef struct {
     unsigned long clusters_max;
     unsigned long clusters_free;
     int sector_max;
     unsigned int sector_size;
     u64 sector_count;
   } sDev_Disk_Info; 
   
   sDev_Disk_Info info;
   sDev_Disk_Info *pbuf = &info;
   
   memset(&info, 0, sizeof(info)); 
     
   int result = sceIoDevctl("ms0:", 0x02425818, &pbuf, sizeof(pbuf), NULL, 0);
   if( result >= 0 )
      *bytes = (info.clusters_free * info.sector_count) * info.sector_size;
   return result;
}

u64 GetFreeMemoryStickSize() {
   u64 bytes = 0;
   ReadMemoryStickFreeSpace(&bytes);
   return bytes;
}

void GetSfoValueByKey(char *sfo, char *key, int *value) { // value
   SFOHeader *header = (SFOHeader *)sfo;
   SFODir *entries = (SFODir *)(sfo+0x14);
   int i;
   for (i = 0; i < header->nitems; i++) {
      if (strcmp(sfo+header->fields_table_offs+entries[i].field_offs, key) == 0) {
         *value = *(int*)(sfo + header->values_table_offs + entries[i].val_offs);
      }
   }
}

void GetSfoStringByKey(char *sfo, char *key, char *value, int size) { // string
   SFOHeader *header = (SFOHeader *)sfo;
   SFODir *entries = (SFODir *)(sfo+0x14);
   int i;
   for (i = 0; i < header->nitems; i++) {
      if (strcmp(sfo+header->fields_table_offs+entries[i].field_offs, key) == 0) {
         memset(value, 0, size);
         strncpy(value, sfo+header->values_table_offs+entries[i].val_offs, size);
      }
   }
}

int DoesFileExist(const char* path) {
   SceUID dir = sceIoOpen(path, PSP_O_RDONLY, 0777);
   if( dir >= 0 ) {
      sceIoClose(dir);  
      return 1; // true
   }
   return 0; // false
} 

int GetFileSize(char *file) {
   SceIoStat info;
   memset(&info, 0, sizeof(info));
   sceIoGetstat(file, &info);
   return info.st_size;
}

void removeChar(char* s, char c) {
   char* d = s;
   do {
      while(*d == c) ++d;
   } while((*s++ = *d++));
}

static void utf8_to_utf16(const char *src, uint16_t *dst) { // https://github.com/TheOfficialFloW/VitaShell/blob/81af70971ba18b8ce86215b04180f1e3d21cdfc9/ime_dialog.c#L56
   int i;
   for (i = 0; src[i];) {
      if ((src[i] & 0xE0) == 0xE0) {
         *(dst++) = ((src[i] & 0x0F) << 12) | ((src[i + 1] & 0x3F) << 6) | (src[i + 2] & 0x3F);
         i += 3;
      } else if ((src[i] & 0xC0) == 0xC0) {
         *(dst++) = ((src[i] & 0x1F) << 6) | (src[i + 1] & 0x3F);
         i += 2;
      } else {
         *(dst++) = src[i];
         i += 1;
      }
   }
  *dst = '\0';
}

void GenerateTarget() {
   char b_title[256] = "", b_id[16] = "", b_version[8] = "";
   char sfo[4096] = "";
   char s_param[64] = "";
   
   int special = 0;
   
   memset(u_id, 0, sizeof(u_id));
   memset(u_title, 0, sizeof(u_title));
   memset(u_version, 0, sizeof(u_version));
   
   sprintf(k_targetname, "UMD9660"); // default
   
   /// AUDIO
   if( k_media & 0x40 ) { 
      sprintf(k_targetpath, "ms0:/ISO/VIDEO/");
      if( AUDIO == TRUE ) { // SFO was dumped
         sprintf(s_param, "extracted/AUDIO_PARAM.SFO");
      }
   }
   
   /// VIDEO
   if( k_media & 0x20 || k_media & 0x4000 ) { // UTAV
      sprintf(k_targetpath, "ms0:/ISO/VIDEO/");
      if( VIDEO == TRUE ) { // SFO was dumped
         sprintf(s_param, "extracted/VIDEO_PARAM.SFO");
      }
   }
   
   /// GAME (or Update)
   if( k_media & 0x10 || k_media & 0x1000 ) { // Seizo Kensa
      sprintf(k_targetpath, "ms0:/ISO/");
      if( GAME == TRUE ) { // SFO was dumped
         sprintf(s_param, "extracted/GAME_PARAM.SFO");
      } else if( UPDATE == TRUE ) { // rare but exists
         sprintf(s_param, "extracted/UPDATE_PARAM.SFO"); // special case for e.g "UCED-01018"
      } 
      
      if( strcmp(k_pvd_cat, "0002") == 0 ) { // special case (UCJB DemoDisc or StealthWipeout disc for example) where SYSTEM volume is "0001" and USER volume is "0002"
         special = 1; // workaround
         sprintf(k_targetpath, "ms0:/ISO/VIDEO/");
         if( AUDIO == TRUE ) sprintf(s_param, "extracted/AUDIO_PARAM.SFO");
         if( VIDEO == TRUE ) sprintf(s_param, "extracted/VIDEO_PARAM.SFO");
      } 
   }
   

   
   /// read from PARAM.SFO
   SceUID fd = sceIoOpen(s_param, PSP_O_RDONLY, 0);
   if (fd >= 0) {
      int size = sceIoLseek(fd, 0, PSP_SEEK_END);
      sceIoLseek(fd, 0, PSP_SEEK_SET);
      sceIoRead(fd, sfo, size);
      sceIoClose(fd);
      
      GetSfoStringByKey(sfo, "TITLE", b_title, sizeof(b_title));
      
      if( GAME == TRUE ) 
         GetSfoStringByKey(sfo, "DISC_ID", b_id, sizeof(b_id));
      
      if( GAME == TRUE ) 
         GetSfoStringByKey(sfo, "DISC_VERSION", b_version, sizeof(b_version));
         
      if( VIDEO == TRUE ) // VIDEO_PARAM.SFO has "MUSIC_VIDEO" = 1
         GetSfoValueByKey(sfo, "MUSIC_VIDEO", &flag_musicvideo);
      
      
      sprintf(u_id, b_id); // save global for displaying in main menu (before adjustments)
      sprintf(u_title, b_title);
      sprintf(u_version, b_version);
   
   
      removeChar(b_title, ' '); // remove whitespaces from Title
      removeChar(b_title, '.'); // remove dots from Title
      removeChar(b_title, ':'); // ..
      removeChar(b_title, '\''); 
      
      
      /// check for none UTF-8 like Japanese, Chinese etc.. (The text encoding for PARAM.SFO files is UTF-16 Little-Endian)
      int i = 0, usetitle = 1;
      while(b_title[++i] != 0) {
         if( b_title[i] < 32 || b_title[i] > 127) // there is some unsupported character
            usetitle = 0; 
      }
         
         
      /// decide file name (uff)
      if( GAME == TRUE ) { // GAME disc
         if( usetitle ) {
            sprintf(k_targetname, "%s_v%s_%s", b_id, b_version, b_title); //eg: "ULES-00811_v1.00_GrandTheftAuto.iso"
         } else {
            sprintf(k_targetname, "%s_v%s", b_id, b_version); //eg: "UTST-99302_v1.00.iso"
         }
         
      } else {  // VIDEO / AUDIO / UPDATE disc
         if( usetitle ) {
            sprintf(k_targetname, "%s", b_title); //eg: "AngerManagement.iso"
         } else {
            /// fallback - use PVD Title instead
            if( k_pvd_titleid[0] != 0 ) { // if pvd is read in obviously
               sprintf(k_targetname, "%s", k_pvd_titleid);
               removeChar(k_targetname, ' '); // remove WhiteSpaces from Title
            } else sprintf(k_targetname, "UMD9660"); // last resort   
         }   
      }
      
      if( special ) { // GAME disc .. with VIDEO/AUDIO USER volume (UCJB DemoDisc or StealthWipeout disc for example)
         if( usetitle ) {
            sprintf(k_targetname, "%s_%s", k_pvd_titleid, b_title); //eg: "ULES-00230_Stealth.iso" or "UCJB-98302_Spiderman2.iso"
         } else {
            /// fallback - use PVD Title instead
            if( k_pvd_titleid[0] != 0 ) { // if pvd is read in obviously
               sprintf(k_targetname, "%s", k_pvd_titleid);
               removeChar(k_targetname, ' '); // remove WhiteSpaces from Title
            } else sprintf(k_targetname, "UMD9660"); // last resort   
         }
      }
   
   } else {
      /// fallback - use PVD Title instead
      if( k_pvd_titleid[0] != 0 ) { // if pvd is read in obviously
         sprintf(k_targetname, "%s", k_pvd_titleid);
         removeChar(k_targetname, ' '); // remove WhiteSpaces from Title
      } else sprintf(k_targetname, "UMD9660"); // last resort   
   } 
   
}

char *PrintKeyCategory(unsigned char byte) { // "translate" the MKI / DKI byte
   switch( byte & 0xF0 ) {
      case 0x00: return "Game";
      case 0x10: return "Audio";
      case 0x20: return "Video";
      case 0x30: return "Unknown"; // only seen in DKI so far
      case 0x40: return "Unknown"; // only seen in DKI so far
   }
   return "error";
}

char *PrintKeyRegionCode(unsigned char byte) { // "translate" the MKI / DKI byte
   switch( byte & 0xF ) {
      /// UMD Code (basically IDPS "ProductCode" - 3)
      case 0x0F: return "W"; // aka "W" / "World"
      case 0x00: return "J1";  // Japan (PSP-1000)
      case 0x01: return "UC2"; // North America (PSP-1001)
      case 0x02: return "CEL"; // Europe (PSP-1004))
      case 0x03: return "KR2"; // Korea (PSP-1005)
      case 0x04: return "CEK"; // UK (PSP-1003)
      case 0x05: return "MX2"; // Latin America / Mexico (PSP-1010)
      case 0x06: return "AU3"; // Australia & NewZealand (PSP-1002)
      case 0x07: return "E12"; // HongKong (PSP-1006)
      case 0x08: return "TW1"; // Taiwan (PSP-1007)
      case 0x09: return "RU3"; // Russia (PSP-1008)
      case 0x0A: return "CN9"; // China (PSP-1009)
   } 
   return "error";
}

char *PrintKeyRegion(unsigned char byte) { // "translate" the MKI / DKI byte   
   switch( byte & 0xF ) {
      /// UMD Code (basically IDPS "ProductCode" - 3)
      case 0x0F: return "World";         // aka "W" / "World"
      case 0x00: return "Japan";         // J1 / Japan (PSP-1000)
      case 0x01: return "North America"; // UC2 / North America (PSP-1001)
      case 0x02: return "Europe";        // CEL / Europe (PSP-1004))
      case 0x03: return "Korea";         // KR2 / Korea (PSP-1005)
      case 0x04: return "United Kingdom"; // CEK / UK (PSP-1003)
      case 0x05: return "Latin America / Mexico"; // MX2 / Latin America / Mexico (PSP-1010)
      case 0x06: return "Australia & New Zealand"; // AU3 / Australia & NewZealand (PSP-1002)
      case 0x07: return "Hong Kong"; // E12 / HongKong (PSP-1006)
      case 0x08: return "Taiwan"; // TW1 / Taiwan (PSP-1007)
      case 0x09: return "Russia"; // RU3 / Russia (PSP-1008)
      case 0x0A: return "China";  // CN9 / China (PSP-1009)      
      
      /// Product Code https://www.psdevwiki.com/psp/Product_Code
      // 0000 0001 0003 -> PSP-X000    (Japan)     -> [0]
      // 0000 0001 0004 -> PSP-X001    (USA)       -> [1]
      // 0000 0001 0005 -> PSP-X004    (Europe)    -> [2]
      // 0000 0001 0006 -> PSP-X005    (Korea)     -> [3]
      // 0000 0001 0007 -> PSP-X003    (UK)        -> [4]
      // 0000 0001 0008 -> PSP-x010    (Mexico)    -> [5]
      // 0000 0001 0009 -> PSP-X002    (Aus, NZ)   -> [6]
      // 0000 0001 000A -> PSP-X006    (HK/Singap) -> [7]
      // 0000 0001 000B -> PSP-X007    (Taiwan)    -> [8]
      // 0000 0001 000C -> PSP-X008    (Russia)    -> [9]
      // 0000 0001 000D -> PSP-X009    (China)     -> [A]
      
   }

   /******* "k_region" **************** https://en.wikipedia.org/wiki/Universal_Media_Disc **********
   "Region 1"  -> 01             = 01 
   "Region 2"  -> 00 & 02 & 04   = 06   
   "Region 3"  -> 
   "Region 4"  -> 05 & 06        = 07   -> e.g. Wedding Crashers (r4)
   "Region 5"  -> 
   "Region 6"  -> 
   "World"     ->                = 0xF
   
   Region Codes from Official Documentation:
      1 US and Canada
      2 Japan, Europe, Middle East, South Africa
      3 South Korea, Taiwan, Hong Kong, Singapore, Southeast Asia
      4 Central America, South America, Oceania
      5 South Asia, Africa, Russia
      6 China (excluding Hong Kong)
      7 Reserved
      8 Reserved
   **************************************************************************************************/
   
   return "error";
}


/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

/**   VLF **/

void SetTitle(char *rco, char *name, char *fmt, ...) {
   va_list list;
   char msg[256];   

   va_start(list, fmt);
   vsprintf(msg, fmt, list);
   va_end(list);

   if( titletext != NULL )
      titletext = (VlfText)vlfGuiRemoveText(titletext);
   
   if(titlepicture != NULL){
      titlepicture = (VlfPicture)vlfGuiRemovePicture(titlepicture);}

   titletext = vlfGuiAddText(0, 0, msg);
   
   if( rco != NULL ) 
      titlepicture = vlfGuiAddPictureResource(rco, name, 0, 0); // x,y doesn't matter here
   else {
      char file[256] = "";
      sprintf(file, "resources/%s.png", name);
      titlepicture = vlfGuiAddPictureFile(file, 0, 0); // x,y doesn't matter here
   }
   
   vlfGuiSetTitleBarEx(titletext, titlepicture, 1, 0, (u32)NULL);
   //vlfGuiSetTitleBar(titletext, titlepicture, 1, 0); // with background

   return;
}

void SetStatus(int showback, int num, int x, int y, int alignment, char *fmt, ...) {
   va_list list;
   char msg[256];

   va_start(list, fmt);
   vsprintf(msg, fmt, list);
   va_end(list);

   if(num == 0) {
      ResetScreen();
   }
   if(vlf_texts[num] != NULL){
      vlf_texts[num] = (VlfText)vlfGuiRemoveText(vlf_texts[num]);
   }

   vlf_texts[num] = vlfGuiAddText(x, y, msg);
   vlfGuiSetTextAlignment(vlf_texts[num], alignment);

   vlfGuiDrawFrame();

   return;
}

void SetBottomDialog(int enter, int back, int (* handler)(int enter), int delete_bd) {
   if (enter && back) {
      vlfGuiBottomDialog(VLF_DI_BACK, VLF_DI_ENTER, 1, 0, VLF_DEFAULT, handler);
   } else if (enter || back) {
      // VLF's dialog cleanup requires a right-side icon.
      vlfGuiBottomDialog(-1, enter ? VLF_DI_ENTER : VLF_DI_BACK, 0, back, VLF_DEFAULT, handler);
   }
}

static void AddTriangleAction(int text_index, char *label, int (*handler)(void *)) {
   triangle_action_icon = vlfGuiAddTriangle(120+25, 254);
   vlf_texts[text_index] = vlfGuiAddText(120+44, 254, label);
   vlfGuiSetTextFontSize(vlf_texts[text_index], TEXTSIZE_SMALL);
   triangle_action_text_index = text_index;
   triangle_action_handler = handler;
   vlfGuiAddEventHandler(PSP_CTRL_TRIANGLE, -1, handler, NULL);
}

static void ClearScreen(int keep_progress_bar) {
   int i;

   for(i = 0; i < vlf_text_items; i++)
      if(vlf_texts[i] != NULL)
         vlf_texts[i] = (VlfText)vlfGuiRemoveText(vlf_texts[i]);
   
   
   /// debug
   #ifdef DEBUG
   if(str_status1 != NULL)  // umd drive status message
      str_status1 = (VlfText)vlfGuiRemoveText(str_status1);

   if(str_status2 != NULL)  // umd drive status message
      str_status2 = (VlfText)vlfGuiRemoveText(str_status2);

   if(str_status3 != NULL)  // umd drive status message
      str_status3 = (VlfText)vlfGuiRemoveText(str_status3);
   #endif
   
   
   /// pictures
   if(logo != NULL)  // "logo.png"
      logo = (VlfPicture)vlfGuiRemovePicture(logo);
   
   if(umdicon != NULL)  // "umdicon"
      umdicon = (VlfPicture)vlfGuiRemovePicture(umdicon);
   
   if(icon != NULL)  // "icon"
      icon = (VlfPicture)vlfGuiRemovePicture(icon);
   
   if(icon0 != NULL)  // "icon0.png"
      icon0 = (VlfPicture)vlfGuiRemovePicture(icon0);
   
   if(button != NULL)  // "button" ressource
      button = (VlfPicture)vlfGuiRemovePicture(button);
   
   if(left != NULL)
      left = vlfGuiRemoveShadowedPicture(left);
   
   if(right != NULL)
      right = vlfGuiRemoveShadowedPicture(right);
  
   
   /// main menu
   if(vlf_text_status1 != NULL)
      vlf_text_status1 = (VlfText)vlfGuiRemoveText(vlf_text_status1);

   if(vlf_text_status2 != NULL)
      vlf_text_status2 = (VlfText)vlfGuiRemoveText(vlf_text_status2);

   if(vlf_text_swapstatus != NULL) 
      vlf_text_swapstatus = (VlfText)vlfGuiRemoveText(vlf_text_swapstatus);

   if(vlf_text_id != NULL)
      vlf_text_id = (VlfText)vlfGuiRemoveText(vlf_text_id);

   if(vlf_text_ver != NULL)
      vlf_text_ver = (VlfText)vlfGuiRemoveText(vlf_text_ver);

   if(vlf_text_media != NULL)
      vlf_text_media = (VlfText)vlfGuiRemoveText(vlf_text_media);

   if(vlf_text_region != NULL)
      vlf_text_region = (VlfText)vlfGuiRemoveText(vlf_text_region);

   if(vlf_text_volume != NULL)
      vlf_text_volume = (VlfText)vlfGuiRemoveText(vlf_text_volume);

   if(vlf_text_description != NULL)
      vlf_text_description = (VlfText)vlfGuiRemoveText(vlf_text_description);

   
   /// dump-screen
   if(vlf_progresstext != NULL)
      vlf_progresstext = (VlfText)vlfGuiRemoveText(vlf_progresstext);

   if(vlf_progresspercent != NULL)
      vlf_progresspercent = (VlfText)vlfGuiRemoveText(vlf_progresspercent);

   if( !keep_progress_bar && vlf_progressbar != NULL ) {
      vlfGuiRemoveProgressBar(vlf_progressbar);
      vlf_progressbar = NULL;
   }

      
   /// in MENU_CONT
   vlfGuiRemoveEventHandler(OnMediaNext);
   vlfGuiRemoveEventHandler(OnMediaPrev);
   
   /// in MENU_MKI
   vlfGuiRemoveEventHandler(OnMkiChangePage);

   if (save_log_status != NULL) {
      vlfGuiRemoveText(save_log_status);
      save_log_status = NULL;
   }
   if (triangle_action_handler != NULL) {
      vlfGuiRemoveEventHandler(triangle_action_handler);
      triangle_action_handler = NULL;
   }
   if (triangle_action_icon != NULL) {
      vlfGuiRemoveShadowedPicture(triangle_action_icon);
      triangle_action_icon = NULL;
   }
   
   vlfGuiCancelCentralMenu();
}

void ResetScreen() {
   ClearScreen(0);
}

void SetFade() {
   vlfGuiSetRectangleFade(0, VLF_TITLEBAR_HEIGHT, 480, 272 - VLF_TITLEBAR_HEIGHT, VLF_FADE_MODE_IN, VLF_FADE_SPEED_FAST, 0, NULL, NULL, 0);
}


/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

/** Menus & Pages **/

void ErrorExitScreen(char* text, int errorcode) {
   VlfText message = vlfGuiAddText(240, 110, text);
   vlfGuiSetTextAlignment(message, VLF_ALIGNMENT_CENTER);
   
   if( errorcode != 0 ) {
      char errorstring[16] = "";
      sprintf(errorstring, "0x%08X", errorcode);
      VlfText code = vlfGuiAddText(240, 140, errorstring);
      vlfGuiSetTextAlignment(code, VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(code, 0.70f);
   }
   vlfGuiCustomBottomDialog(NULL, "Exit", 0, 1, VLF_DEFAULT, OnErrorExit);
   
   while(1) vlfGuiDrawFrame();
}


enum { DUMP_PATH_LINES = 6, DUMP_OUTPUT_WIDTH = 428 };

enum {
   DUMP_VIEW_TOGGLE = 1,
   DUMP_FILE_LABEL,
   DUMP_FILE_NAME,
   DUMP_FILE_CONTINUATION,
   DUMP_PERCENT_LABEL = DUMP_FILE_NAME + DUMP_PATH_LINES, DUMP_PERCENT,
   DUMP_WRITTEN_LABEL, DUMP_WRITTEN,
   DUMP_TIMES_LABEL, DUMP_TIMES,
   DUMP_SECTOR_LABEL, DUMP_SECTOR,
   DUMP_RATE_LABEL, DUMP_RATE,
   DUMP_FREE_LABEL, DUMP_FREE
};

static void FormatDumpDuration(char *text, size_t size, u64 seconds) {
   snprintf(text, size, "%02u:%02u:%02u", (unsigned int)(seconds / 3600),
            (unsigned int)((seconds / 60) % 60), (unsigned int)(seconds % 60));
}

static int OnToggleDumpDetails(void *param) {
   if( mode == MENU_DUMP_PROGRESS && (flag_dump_umd == START || flag_dump_umd == INPROGRESS) ) {
      dump_show_details = !dump_show_details;
      dump_view_changed = 1;
   }
   return VLF_EV_RET_REMOVE_EVENT;
}

static void AddDumpDetail(int slot, int x, int y, char *label) {
   vlf_texts[slot - 1] = vlfGuiAddText(x, y, label);
   vlfGuiSetTextAlignment(vlf_texts[slot - 1], VLF_ALIGNMENT_LEFT);
   vlfGuiSetTextFontSize(vlf_texts[slot - 1], TEXTSIZE_SMALL);
   vlf_texts[slot] = vlfGuiAddText(x, y + 17, "--");
   vlfGuiSetTextAlignment(vlf_texts[slot], VLF_ALIGNMENT_LEFT);
   vlfGuiSetTextFontSize(vlf_texts[slot], 0.75f);
}

static const struct {
   int slot;
   char *label;
} dump_detail_fields[] = {
   { DUMP_PERCENT, "Progress" }, { DUMP_WRITTEN, "Written" },
   { DUMP_TIMES, "Elapsed / est. left" }, { DUMP_SECTOR, "Current / last sector (LBA)" },
   { DUMP_RATE, "Read speed" }, { DUMP_FREE, "Free on Memory Stick" }
};

// VLF uses its shared intraFont for text. Normalize the measured width to
// this screen's text size without changing the shared font's current style.
struct intraFont;
extern struct intraFont *vlfMainFont;
extern float intraFontMeasureTextUCS2(struct intraFont *font, const uint16_t *text);

static float DumpFontScale(void) {
   float current_size;
   if( vlfMainFont == NULL )
      return 0.0f;

   // The intraFont bundled with VLF stores its active text size at +0x34.
   memcpy(&current_size, (const unsigned char *)vlfMainFont + 0x34, sizeof(current_size));
   if( !(current_size > 0.0f && current_size <= 4.0f) )
      return 0.0f;
   return TEXTSIZE_SMALL / current_size;
}

static int DumpLineLength(uint16_t *text, int length, float scale) {
   if( scale <= 0.0f )
      return length > 48 ? 48 : length;
   if( intraFontMeasureTextUCS2(vlfMainFont, text) * scale <= DUMP_OUTPUT_WIDTH )
      return length;

   int low = 1, high = length;
   while( low < high ) {
      int mid = (low + high + 1) / 2;
      uint16_t next = text[mid];
      text[mid] = 0;
      float width = intraFontMeasureTextUCS2(vlfMainFont, text) * scale;
      text[mid] = next;
      if( width <= DUMP_OUTPUT_WIDTH )
         low = mid;
      else
         high = mid - 1;
   }
   return low;
}

static void SetDumpOutputPath(uint16_t *path, int length, float scale) {
   float size = TEXTSIZE_SMALL;
   if( scale > 0.0f ) {
      // Leave space for the last glyph on each line when wrapping a very long path.
      float width = intraFontMeasureTextUCS2(vlfMainFont, path) * scale;
      float capacity = DUMP_PATH_LINES * (DUMP_OUTPUT_WIDTH - 18);
      if( width > capacity ) {
         size *= capacity / width;
         scale *= capacity / width;
      }
   }

   int lines = 0;
   for( int i = 0; i < DUMP_PATH_LINES; i++ ) {
      int count = DumpLineLength(path, length, scale);
      if( count > 0 )
         lines++;
      uint16_t next = path[count];
      path[count] = 0;
      vlfGuiSetTextFontSize(vlf_texts[DUMP_FILE_NAME + i], size);
      vlfGuiSetTextW(vlf_texts[DUMP_FILE_NAME + i], path);
      path[count] = next;
      path += count;
      length -= count;
   }

   int first_y = lines > 2 ? 96 + (lines - 2) * 13 : 96;
   int row_height = (210 - first_y) / 2;
   if( row_height > 43 )
      row_height = 43;
   for( unsigned int i = 0; i < sizeof(dump_detail_fields) / sizeof(dump_detail_fields[0]); i++ ) {
      int slot = dump_detail_fields[i].slot;
      int x = i % 2 ? 250 : 26;
      int y = first_y + (i / 2) * row_height;
      vlfGuiSetTextXY(vlf_texts[slot - 1], x, y);
      vlfGuiSetTextXY(vlf_texts[slot], x, y + 17);
   }
}

static void SetDumpOutputName(void) {
   const char *path = dump_output_path;
   if( !dump_show_details ) {
      const char *slash = strrchr(path, '/');
      if( slash != NULL )
         path = slash + 1;
   }

   uint16_t text[sizeof(dump_output_path) + 7];
   utf8_to_utf16(path, text);
   int length = 0;
   while( text[length] )
      length++;
   float scale = DumpFontScale();
   if( dump_show_details ) {
      SetDumpOutputPath(text, length, scale);
      return;
   }

   int first = DumpLineLength(text, length, scale);
   uint16_t next = text[first];
   text[first] = 0;
   vlfGuiSetTextW(vlf_texts[DUMP_FILE_NAME], text);
   text[first] = next;

   uint16_t *second = text + first;
   int remaining = length - first;
   int count = DumpLineLength(second, remaining, scale);
   if( count < remaining ) {
      // Keep the extension visible if the name needs more than two lines.
      const uint16_t suffix[] = {'.', '.', '.', '.', 'i', 's', 'o', 0};
      if( scale <= 0.0f && count > 41 )
         count = 41;
      for( ;; ) {
         memcpy(second + count, suffix, sizeof(suffix));
         if( scale <= 0.0f || count == 0 ||
             intraFontMeasureTextUCS2(vlfMainFont, second) * scale <= DUMP_OUTPUT_WIDTH )
            break;
         count--;
      }
   }
   vlfGuiSetTextW(vlf_texts[DUMP_FILE_CONTINUATION], second);
}

static void AddDumpOutputName(int x, int y, int alignment) {
   int count = dump_show_details ? DUMP_PATH_LINES : 2;
   int spacing = dump_show_details ? 13 : 15;
   for( int i = 0; i < count; i++ ) {
      int slot = DUMP_FILE_NAME + i;
      vlf_texts[slot] = vlfGuiAddText(x, y + i * spacing, "--");
      vlfGuiSetTextAlignment(vlf_texts[slot], alignment);
      vlfGuiSetTextFontSize(vlf_texts[slot], TEXTSIZE_SMALL);
   }
}

static void AddDumpDetails(void) {
   vlf_texts[DUMP_FILE_LABEL] = vlfGuiAddText(26, 42, "Output file");
   vlfGuiSetTextAlignment(vlf_texts[DUMP_FILE_LABEL], VLF_ALIGNMENT_LEFT);
   vlfGuiSetTextFontSize(vlf_texts[DUMP_FILE_LABEL], TEXTSIZE_SMALL);
   AddDumpOutputName(26, 60, VLF_ALIGNMENT_LEFT);
   for( unsigned int i = 0; i < sizeof(dump_detail_fields) / sizeof(dump_detail_fields[0]); i++ )
      AddDumpDetail(dump_detail_fields[i].slot, i % 2 ? 250 : 26,
                    96 + (i / 2) * 43, dump_detail_fields[i].label);
}

// The bundled VLF stores these model matrices before its progress state.
// Offscreen placement keeps its interpolation running while Details is open.
static const int dump_bar_matrix_offsets[] = { 0x20, 0x60 };

static void CreateDumpProgressBar(int y) {
   vlf_progressbar = vlfGuiAddProgressBar(y);
   dump_bar_hidden = 0;
   dump_bar_can_move = 0;
   if( vlf_progressbar == NULL )
      return;

   unsigned char *bar = (unsigned char *)vlf_progressbar;
   for( unsigned int i = 0; i < sizeof(dump_bar_matrix_offsets) / sizeof(dump_bar_matrix_offsets[0]); i++ ) {
      ScePspFMatrix4 matrix;
      memcpy(&matrix, bar + dump_bar_matrix_offsets[i], sizeof(matrix));
      if( matrix.x.x != 1.0f || matrix.y.y != 1.0f || matrix.z.z != 1.0f || matrix.w.w != 1.0f ||
          !(matrix.w.x >= -480.0f && matrix.w.x <= 480.0f) )
         return;
      dump_bar_x[i] = matrix.w.x;
   }
   dump_bar_can_move = 1;
}

static void SetDumpProgressBarHidden(int hidden) {
   if( vlf_progressbar == NULL || hidden == dump_bar_hidden )
      return;

   if( dump_bar_can_move ) {
      unsigned char *bar = (unsigned char *)vlf_progressbar;
      for( unsigned int i = 0; i < sizeof(dump_bar_matrix_offsets) / sizeof(dump_bar_matrix_offsets[0]); i++ ) {
         float x = dump_bar_x[i] + (hidden ? 1024.0f : 0.0f);
         memcpy(bar + dump_bar_matrix_offsets[i] + offsetof(ScePspFMatrix4, w) +
                offsetof(ScePspFVector4, x), &x, sizeof(x));
      }
   } else {
      vlfGuiSetProgressBarFade(vlf_progressbar, hidden ? VLF_FADE_MODE_OUT : VLF_FADE_MODE_IN,
                               VLF_FADE_SPEED_SUPER_FAST, 0);
   }
   dump_bar_hidden = hidden;
}

void DumpInProgress() {
   int x = 480/2, y = 272/2;
   
   /// debug messages (calculated in main loop though)
   #ifdef DEBUG
   str_status1 = (VlfText)vlfGuiAddText(x, y-100, "debug 0");
   vlfGuiSetTextFontSize(str_status1, TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(str_status1, VLF_ALIGNMENT_CENTER);   
   str_status2 = (VlfText)vlfGuiAddText(x, y-80, "debug 1");
   vlfGuiSetTextFontSize(str_status2, TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(str_status2, VLF_ALIGNMENT_CENTER);   
   str_status3 = (VlfText)vlfGuiAddText(x, y-60, "debug 2");
   vlfGuiSetTextFontSize(str_status3, TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(str_status3, VLF_ALIGNMENT_CENTER);
   #endif

   if( vlf_progressbar == NULL )
      CreateDumpProgressBar(y);
   SetDumpProgressBarHidden(dump_show_details);

   if( dump_show_details ) {
      AddDumpDetails();
   } else {
      AddDumpOutputName(x, 72, VLF_ALIGNMENT_CENTER);
      vlf_progresstext = vlfGuiAddText(x-160, y-25, "Preparing drive...");
      vlfGuiSetTextAlignment(vlf_progresstext, VLF_ALIGNMENT_LEFT);
      vlf_progresspercent = vlfGuiAddText(x, y+15, "--");
      vlfGuiSetTextAlignment(vlf_progresspercent, VLF_ALIGNMENT_CENTER);
   }

   SetDumpOutputName();
   AddTriangleAction(DUMP_VIEW_TOGGLE, dump_show_details ? "Progress" : "Details", OnToggleDumpDetails);
   vlfGuiBottomDialog(-1, VLF_DI_CANCEL, 0, 1, VLF_DEFAULT, OnDumpInProgress);
}

static void CaptureDumpLogSfo(void) {
   if( flag_content != DONE )
      return;

   int available[] = { GAME, VIDEO, AUDIO, UPDATE };
   for( unsigned int i = 0; i < sizeof(dump_sfo_files) / sizeof(dump_sfo_files[0]); ++i ) {
      if( !available[i] || dump_sfo[i].length )
         continue;

      char path[40];
      snprintf(path, sizeof(path), "extracted/%s_PARAM.SFO", dump_sfo_files[i].type);
      SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
      if( fd < 0 )
         continue;

      SceOff size = sceIoLseek(fd, 0, PSP_SEEK_END);
      if( size >= (SceOff)sizeof(SFOHeader) && size <= (SceOff)sizeof(dump_sfo[i].data) &&
          sceIoLseek(fd, 0, PSP_SEEK_SET) == 0 &&
          sceIoRead(fd, dump_sfo[i].data, size) == size )
         dump_sfo[i].length = size;
      sceIoClose(fd);
   }
}

static void BeginDumpLogMetadata(int multi_volume) {
   dump_log_multi_volume = multi_volume;
   memset(k_dump_log_pvd, 0, sizeof(k_dump_log_pvd));
   for( unsigned int i = 0; i < sizeof(dump_sfo) / sizeof(dump_sfo[0]); ++i )
      dump_sfo[i].length = 0;
   CaptureDumpLogPvd();
   CaptureDumpLogSfo();
}

static void StartDumpStage(void) {
   CaptureDumpLogSfo();
   if( DUMP_FULL && flag_read_pvd == NOTRUN )
      flag_read_pvd = START;
   memset(&dump_progress, 0, sizeof(dump_progress));
   dump_view_changed = 0;
   k_dump_total_sectors = 0;
   DumpInProgress();
   SetFade();
   flag_dump_umd = START;
}

static void UpdateDumpProgress(void) {
   if( dump_view_changed ) {
      dump_view_changed = 0;
      ClearScreen(1);
      vlfGuiCancelBottomDialog();
      DumpInProgress();
      dump_progress.next_detail_refresh = 0;
      dump_progress.next_free_check = 0;
   }

   u64 now = sceKernelGetSystemTimeWide();
   int total = flag_dump_umd == INPROGRESS ? k_dump_total_sectors : 0;
   if( total < 0 )
      total = 0;
   int copied = total > 0 ? k_sectors_dumped : 0;
   if( copied > total )
      copied = total;
   int percent = total > 0 ? (int)((100ULL * copied) / total) : 0;
   if( vlf_progressbar != NULL && total > 0 )
      vlfGuiProgressBarSetProgress(vlf_progressbar, percent);

   if( dump_show_details ) {
      if( now < dump_progress.next_detail_refresh )
         return;
      dump_progress.next_detail_refresh = now + 100000;
   }

   u64 copied_bytes = (u64)copied * 0x800;

   if( total > 0 ) {
      if( !dump_progress.target_known ) {
         snprintf(dump_output_path, sizeof(dump_output_path), "%s", k_target);
         dump_progress.target_known = 1;
         SetDumpOutputName();
      }
      if( !dump_progress.sample_at ) {
         dump_progress.sample_at = now;
         dump_progress.sample_sectors = copied;
      } else if( now - dump_progress.sample_at >= 500000 ) {
         int sectors = copied - dump_progress.sample_sectors;
         dump_progress.bytes_per_second = sectors > 0 ?
            ((u64)sectors * 0x800 * 1000000) / (now - dump_progress.sample_at) : 0;
         dump_progress.sample_at = now;
         dump_progress.sample_sectors = copied;
      }
   }

   char *phase = "Preparing drive...";
   if( flag_dump_umd == START && dump_preservation && k_full_stage != 2 )
      phase = "Saving PFI and MKI...";
   else if( total > 0 && copied == total )
      phase = "Finalizing ISO...";
   else if( total > 0 )
      phase = k_media_format_version == 1 ?
              (k_first_lba > 0 ? "Reading USER volume" : "Reading SYSTEM volume") : "Reading disc";

   if( !dump_show_details ) {
      if( vlf_progresstext != NULL ) {
         if( total > 0 && copied < total )
            vlfGuiSetTextF(vlf_progresstext, "Dumping sector 0x%X ...", DUMP_FULL ? copied : k_first_lba + copied);
         else
            vlfGuiSetText(vlf_progresstext, phase);
      }
      if( vlf_progresspercent != NULL )
         vlfGuiSetTextF(vlf_progresspercent, "%d%% (%s)", percent, PrintHumanReadable(copied_bytes));
      return;
   }

   if( now >= dump_progress.next_free_check ) {
      dump_progress.free_available = ReadMemoryStickFreeSpace(&dump_progress.free_bytes) >= 0;
      dump_progress.next_free_check = now + 1000000;
      vlfGuiSetText(vlf_texts[DUMP_FREE], dump_progress.free_available ?
                    PrintHumanReadable(dump_progress.free_bytes) : "Unavailable");
   }

   if( total > 0 ) {
      char written[16];
      snprintf(written, sizeof(written), "%s", PrintHumanReadable(copied_bytes));
      vlfGuiSetTextF(vlf_texts[DUMP_WRITTEN], "%s / %s", written,
                     PrintHumanReadable((u64)total * 0x800));
      vlfGuiSetTextF(vlf_texts[DUMP_PERCENT], "%d%%", percent);
      unsigned int first_lba = DUMP_FULL ? 0 : k_first_lba;
      unsigned int last_lba = first_lba + total - 1;
      unsigned int current_lba = copied < total ? first_lba + copied : last_lba;
      vlfGuiSetTextF(vlf_texts[DUMP_SECTOR], "0x%X / 0x%X", current_lba, last_lba);
   } else {
      vlfGuiSetText(vlf_texts[DUMP_WRITTEN], "--");
      vlfGuiSetText(vlf_texts[DUMP_PERCENT], "--");
      vlfGuiSetText(vlf_texts[DUMP_SECTOR], "--");
   }

   unsigned int elapsed = (now - dump_started_at) / 1000000;
   u64 speed = dump_progress.bytes_per_second;
   if( speed > 0 && total > 0 ) {
      u64 bytes_left = (u64)(total - copied) * 0x800;
      unsigned int remaining = (bytes_left + speed - 1) / speed;
      int show_minutes = remaining >= 60;
      unsigned int amount = show_minutes ? (remaining + 30) / 60 : remaining;
      const char *unit = show_minutes ? "Minute" : "Second";
      vlfGuiSetTextF(vlf_texts[DUMP_TIMES], "%02u:%02u / %u %s%s",
                     elapsed / 60, elapsed % 60, amount, unit, amount == 1 ? "" : "s");
      vlfGuiSetTextF(vlf_texts[DUMP_RATE], "%s/s", PrintHumanReadable(speed));
   } else {
      vlfGuiSetTextF(vlf_texts[DUMP_TIMES], "%02u:%02u / --", elapsed / 60, elapsed % 60);
      vlfGuiSetText(vlf_texts[DUMP_RATE], "--");
   }
}

static int ReadPvdDigits(const unsigned char **bytes, int count) {
   int value = 0;
   while( count-- > 0 )
      value = value * 10 + *(*bytes)++ - '0';
   return value;
}

static int ParsePvdCreationTime(const unsigned char *pvd, ScePspDateTime *time, int *offset_minutes) {
   for( int i = 0; i < 16; ++i ) {
      if( pvd[i] < '0' || pvd[i] > '9' )
         return 0;
   }

   // ECMA-119 stores the offset as a signed count of 15-minute intervals.
   int offset = pvd[16] < 0x80 ? pvd[16] : pvd[16] - 0x100;
   if( offset < -48 || offset > 52 )
      return 0;
   *offset_minutes = offset * 15;

   time->year = ReadPvdDigits(&pvd, 4);
   time->month = ReadPvdDigits(&pvd, 2);
   time->day = ReadPvdDigits(&pvd, 2);
   time->hour = ReadPvdDigits(&pvd, 2);
   time->minute = ReadPvdDigits(&pvd, 2);
   time->second = ReadPvdDigits(&pvd, 2);
   time->microsecond = ReadPvdDigits(&pvd, 2) * 10000;
   return time->year > 0 && sceRtcCheckValid(time) == 0;
}

static int SetIsoFileTimes(SceIoStat *info, int stat_result) {
   ScePspDateTime pvd_time;
   int offset;
   if( !ParsePvdCreationTime(k_dump_pvd_created, &pvd_time, &offset) )
      return 0;

   int offset_abs = offset < 0 ? -offset : offset;
   if( stat_result < 0 )
      return stat_result;

   u64 ticks, local_ticks;
   int result = sceRtcGetTick(&pvd_time, &ticks);
   if( result < 0 )
      return result;

   u64 offset_ticks = (u64)offset_abs * 60 * sceRtcGetTickResolution();
   if( offset >= 0 && ticks < offset_ticks )
      return -1;

   u64 utc_ticks = offset < 0 ? ticks + offset_ticks : ticks - offset_ticks;
   // The Memory Stick file system stores a local date and time.
   result = sceRtcConvertUtcToLocalTime(&utc_ticks, &local_ticks);
   if( result < 0 )
      return result;

   ScePspDateTime local_time;
   result = sceRtcSetTick(&local_time, &local_ticks);
   if( result < 0 )
      return result;
   if( local_time.year < 1980 || local_time.year > 2107 )
      return -1;

   info->sce_st_ctime = info->sce_st_mtime = local_time;
   const int creation_time = 0x0008, modification_time = 0x0020;
   return sceIoChstat(k_target, info, creation_time | modification_time);
}

void DumpSuccess() {
   int t = 0, x = 480/2, y = 90;
   char elapsed_time[16];
   FormatDumpDuration(elapsed_time, sizeof(elapsed_time), (sceKernelGetSystemTimeWide() - dump_started_at) / 1000000);
   SceIoStat iso_info;
   int size_result = sceIoGetstat(k_target, &iso_info);

   int timestamp_result = SetIsoFileTimes(&iso_info, size_result);
   CaptureDumpLogSfo();
   mode = MENU_DUMP_SUCCESS;
   PrepareDumpLog(elapsed_time, timestamp_result);
   int log_saved = dump_preservation && SaveDumpLog();

   /// debug messages (calculated in main loop though)
   #ifdef DEBUG
   str_status1 = (VlfText)vlfGuiAddText(x, y-100, "debug 0");
   vlfGuiSetTextFontSize(str_status1, TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(str_status1, VLF_ALIGNMENT_CENTER);   
   str_status2 = (VlfText)vlfGuiAddText(x, y-80, "debug 1");
   vlfGuiSetTextFontSize(str_status2, TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(str_status2, VLF_ALIGNMENT_CENTER);   
   str_status3 = (VlfText)vlfGuiAddText(x, y-60, "debug 2");
   vlfGuiSetTextFontSize(str_status3, TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(str_status3, VLF_ALIGNMENT_CENTER);
   #endif
   
   vlf_texts[++t] = vlfGuiAddText(x, y, dump_preservation && !log_saved ? "ISO saved" : "Success!");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+30, k_target);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   
   char crc[9];
   snprintf(crc, sizeof(crc), "%08X", k_crc32);
   const struct {
      int column;
      char *label;
      char *value;
   } fields[] = {
      { 90,  "ISO Size:", size_result >= 0 ? PrintHumanReadable(iso_info.st_size) : "Unavailable" },
      { 240, "Time Elapsed:", elapsed_time },
      { 390, "CRC32:", crc }
   };

   for( unsigned int i = 0; i < sizeof(fields) / sizeof(fields[0]); i++ ) {
      vlf_texts[++t] = vlfGuiAddText(fields[i].column, y + 70, fields[i].label);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlf_texts[++t] = vlfGuiAddText(fields[i].column, y + 92, fields[i].value);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   }

   if( !dump_preservation )
      AddTriangleAction(++t, "Save Log", OnSaveDumpLog);
   save_log_status = vlfGuiAddText(x, y+134, dump_preservation ?
                                  (log_saved ? "Logfile saved!" : "Could not save log!") : "");
   vlfGuiSetTextAlignment(save_log_status, VLF_ALIGNMENT_CENTER);
   vlfGuiSetTextFontSize(save_log_status, TEXTSIZE_SMALL);

   SetBottomDialog(0, 1, OnDumpSuccess, 1);
   SetFade();
}

void DumpAborted() {
   int t = 0, x = 480/2, y = 120;
   vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "Aborted!");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         
   SetBottomDialog(0, 1, OnDumpAborted, 1);
   SetFade();
}

void DumpFailed() {
   int t = 0, x = 480/2, y = 110;
   
   /// debug messages (calculated in main loop though)
   #ifdef DEBUG
   str_status1 = (VlfText)vlfGuiAddText(x, y-100, "debug 0");
   vlfGuiSetTextFontSize(str_status1, TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(str_status1, VLF_ALIGNMENT_CENTER);   
   str_status2 = (VlfText)vlfGuiAddText(x, y-80, "debug 1");
   vlfGuiSetTextFontSize(str_status2, TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(str_status2, VLF_ALIGNMENT_CENTER);   
   str_status3 = (VlfText)vlfGuiAddText(x, y-60, "debug 2");
   vlfGuiSetTextFontSize(str_status3, TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(str_status3, VLF_ALIGNMENT_CENTER);
   #endif
   
   vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "Failed!");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+30, "0x%08X", k_error);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         
   SetBottomDialog(0, 1, OnDumpFailed, 1);
   SetFade();
}


void DumpMenu_Swap() {
   int t = 0, x = 480/2, y = 120;
   
   // vlfGuiMessageDialog("Now open and close the UMD Drive!", VLF_MD_TYPE_NORMAL|VLF_MD_BUTTONS_NONE); // stopped working, why?
   
   /* if( k_full_stage == 2 ) { // full dump in progress
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y-55, "SYSTEM volume done!\r\nNext is the USER volume..");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   } */
   
   vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "Please open and close the UMD Drive!");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_text_swapstatus = (VlfText)vlfGuiAddText(x, y+25, "");
   vlfGuiSetTextAlignment(vlf_text_swapstatus, VLF_ALIGNMENT_CENTER);
   
   SetBottomDialog(0, 1, OnBackToDumpMenu, 1); // Circle
}

void DumpMenu_Check() {
   int t = 0, x = 480/2, y = 90;
   
   GenerateTarget(); // sets "k_targetpath" & "k_targetname" depending on media type, SFO, PVD..
   
   u64 filesize = (DUMP_FULL ? k_sectors : (k_media_format_version ? (k_first_lba ? k_sectors_vol1 : k_sectors_vol0) : k_sectors )) * 0x800; // bytes     // (we do not use size from PVD here because of special cases like UMDT-99813)
   if( !DUMP_FULL && *(int*)&k_pvd[0] == 0x30444301 && *(int*)&k_pvd[0x50] * 0x800 < filesize ) filesize = *(int*)&k_pvd[0x50] * 0x800; // actually use PVD size if available and smaller
   // Reserve space for the PFI, MKI and log as well as the ISO.
   u64 required_space = filesize + (dump_preservation ? 0x4800 + sizeof(dump_log_text) : 0);
   u64 freespace = GetFreeMemoryStickSize(); // bytes

   char targetfile[512] = "";
   sprintf(targetfile, "%s%s%s.iso", k_targetpath, k_targetname, DUMP_SUFFIX);
      
   // these could be vlfGuiMessageDialog(s)
   
   /// ERROR - WRONG REGION
   if( 0 ) { 
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "Error");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=40, "Wrong region.");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=20, "Key not present on IDStorage on this PSP.");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      
      SetBottomDialog(0, 1, OnBackToDumpMenu, 1); // Circle
   
   
   /// WARNING - target already exists
   } else if( DoesFileExist(targetfile) ) { 
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "Warning");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);

      sprintf(buffer, "%s", targetfile);
      utf8_to_utf16(buffer, widebuffer);
      vlf_texts[++t] = (VlfText)vlfGuiAddTextW(x, y+=40, widebuffer);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=20, "..already exists and will be overwritten!");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      
      SetBottomDialog(1, 1, OnCheck, 1);
      
   
   /// ERROR - gathering critical needed info failed
   } else if( flag_getinfo == ERROR || flag_read_pfi == ERROR || flag_read_mki == ERROR ) {
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "Error");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=40, "Problem reading disc data.");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      
      vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=20, "0x%08X", k_error); // last error code
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      
      SetBottomDialog(0, 1, OnBackToDumpMenu, 1); // Circle
   
   
   /// ERROR - NO MEMORY STICK
   } else if( STATUS_MST == 0 ) { 
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "Error");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=40, "No MemoryStick inserted.");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      
      SetBottomDialog(0, 1, OnBackToDumpMenu, 1); // Circle
      
      
   /// ERROR - NOT ENOUGH SPACE
   } else if( required_space >= freespace ) {
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "Error");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=40, "Not enough free space on the MemoryStick.");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      
      vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=20, "Another %s are needed.", PrintHumanReadable(required_space-freespace));
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      
      SetBottomDialog(0, 1, OnBackToDumpMenu, 1); // Circle
   
   } else { // all good - continue automatically
      DumpMenu_Summary();
   }
   
}

void DumpMenu_Summary() {
   int t = 0, x = 480/2, y = 50;
   
   summary_status = STATUS_UMD;
   
   ///// ////// ////// ///// ////// ////// ///// ////// ////// 
   
   /// File
   vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=30, "Target Filename:");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   sprintf(buffer, "%s%s.iso", k_targetname, DUMP_SUFFIX);
   utf8_to_utf16(buffer, widebuffer);
   vlf_texts[++t] = (VlfText)vlfGuiAddTextW(x, y+=22, widebuffer);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   y+= 10;
   
   
   /// Folder
   vlf_texts[++t] = (VlfText)vlfGuiAddText(90, y+=30, "Target Folder:");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(90, y+=22, "%s", k_targetpath);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   y-=52; 
   
   
   /// Size
   vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2, y+=30, "Target Size:");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   u64 filesize = (DUMP_FULL ? k_sectors : (k_media_format_version ? (k_first_lba ? k_sectors_vol1 : k_sectors_vol0) : k_sectors )) * 0x800; // bytes     // (we do not use size from PVD here because of special cases like UMDT-99813)
   if( !DUMP_FULL && *(int*)&k_pvd[0] == 0x30444301 && *(int*)&k_pvd[0x50] * 0x800 < filesize ) filesize = *(int*)&k_pvd[0x50] * 0x800; // actually use PVD size if available and smaller
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2, y+=22, "%s", PrintHumanReadable(filesize));
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);

   y-=52; 
   
   
   /// Date
   vlf_texts[++t] = (VlfText)vlfGuiAddText(390, y+=30, "Target Date:");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(390, y+=22, "%s", k_pvd_date);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);

      
   //// //// //// ///// ///// //// //// //// //// //// //// //// //// //// ////
   
   /* DEBUG
   vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "SYSTEM volume");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "k_sectors: 0x%X", k_sectors);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   //vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=20, "Size: %d bytes", k_sectors * 0x800);
   //vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   if( k_media_format_version == 1 ) {
      vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "k_sectors_vol0: 0x%X", k_sectors_vol0);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      
      vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "k_sectors_vol1: 0x%X", k_sectors_vol1);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   } y+=8;
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "k_first_lba: 0x%X", k_first_lba);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   
   //// //// //// ///// ///// //// //// //// //// //// //// //// //// //// ////
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "k_targetpath: %s", k_targetpath);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "k_targetname: %s", k_targetname);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   y+=8;
   
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "Date: %s", k_pvd_date);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "ID: %s", k_pvd_titleid);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "KEY: %s", k_pvd_key);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=15, "CAT: %s", k_pvd_cat);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   */
   
   //// //// //// ///// ///// //// //// //// //// //// //// //// //// //// ////
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, 210, "Start", 0);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   vlfGuiSetTextFocus(vlf_texts[t]);
   
   SetBottomDialog(1, 1, OnBackToDumpMenu, 1);
   SetFade();
}

void DumpMenu_Mki(int page) {
   int t = 0, x = 480/2, y = 80;
   
   summary_status = STATUS_UMD;
   
   char mkitarget[1024] = {0};
   if( flag_sfo == DONE && k_targetname[0] != 0 ) { // SFO info
      sprintf(mkitarget, "%s%s_MKI.bin", k_targetpath, k_targetname);

   } else if( flag_read_pvd == DONE && k_pvd_titleid[0] != 0 ) { // fallback PVD info
      sprintf(mkitarget, "%s%s_%s_MKI.bin", k_targetpath, k_pvd_titleid, k_pvd_key);

   } else sprintf(mkitarget, "ms0:/ISO/UMD9660_MKI.bin"); // fallback default
	  
   if( page == 0 ) {
	   
      /// File
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=30, "Target:");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
            
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=22, mkitarget);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      
      //// //// //// ///// ///// //// //// //// //// //// //// //// //// //// ////
      
      vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, 200, "Start", 0);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFocus(vlf_texts[t]);
      
      SetBottomDialog(1, 1, OnBackToDumpMenu, 1);
      
	  
   } else if ( page == 1 ) {
	   
      y = 120;
      SetStatus(0, 0, x, y, VLF_ALIGNMENT_CENTER, "Please wait...");
      
      while( flag_dump_mki != DONE && flag_dump_mki != ERROR)
         sceKernelDelayThread(5000);
      
      if( flag_dump_mki == DONE ) {
         y = 110;
         SetStatus(0, 0, x, y, VLF_ALIGNMENT_CENTER, "Success!");
      
         vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=30, "Saved to %s", mkitarget);
         vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      }
   
      if( flag_dump_mki == ERROR )
         SetStatus(0, 0, x, y, VLF_ALIGNMENT_CENTER, "Failed!");
      
      SetBottomDialog(0, 1, OnBackToDumpMenu, 1); // Circle
      
   }
   
   SetFade();
}

void DumpMenu_Pfi(int page) {
   int t = 0, x = 480/2, y = 80;
   
   summary_status = STATUS_UMD;
   
   char pfitarget[1024] = {0};
   if( flag_sfo == DONE && k_targetname[0] != 0 ) { // SFO info
      sprintf(pfitarget, "%s%s_PFI.bin", k_targetpath, k_targetname);

   } else if( flag_read_pvd == DONE && k_pvd_titleid[0] != 0 ) { // fallback PVD info
      sprintf(pfitarget, "%s%s_%s_PFI.bin", k_targetpath, k_pvd_titleid, k_pvd_key);

   } else sprintf(pfitarget, "ms0:/ISO/UMD9660_PFI.bin"); // fallback default
	  
   if( page == 0 ) {
	   
      /// File
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=30, "Target:");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         
      vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=22, pfitarget);
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
        
      //// //// //// ///// ///// //// //// //// //// //// //// //// //// //// ////
      
      vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, 200, "Start", 0);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFocus(vlf_texts[t]);
      
      SetBottomDialog(1, 1, OnBackToDumpMenu, 1);
      
	  
   } else if ( page == 1 ) {
	   
      y = 120;
      SetStatus(0, 0, x, y, VLF_ALIGNMENT_CENTER, "Please wait...");
      
      while( flag_dump_pfi != DONE && flag_dump_pfi != ERROR)
         sceKernelDelayThread(5000);
      
      if( flag_dump_pfi == DONE ) {
         y = 110;
         SetStatus(0, 0, x, y, VLF_ALIGNMENT_CENTER, "Success!");
            
         vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=30, "Saved to %s", pfitarget);
         vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      }
     
      if( flag_dump_pfi == ERROR )
         SetStatus(0, 0, x, y, VLF_ALIGNMENT_CENTER, "Failed!");
      
      SetBottomDialog(0, 1, OnBackToDumpMenu, 1); // Circle
      
   }
   
   SetFade();
}

void DumpMenu_Spock() {

   flag_read_spk = START; // trigger dump
   
   int t = 0, x = 480/2, y = 60;
   
   while( flag_read_spk != DONE)
      sceKernelDelayThread(5000);
   
   /// SPOCK 1
   /* vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=20, "Spock 1"); // needs spock restart - so always different
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=25, "%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X", k_spk1[0], k_spk1[1], k_spk1[2], k_spk1[3], k_spk1[4], k_spk1[5], k_spk1[6], k_spk1[7], k_spk1[8], k_spk1[9], k_spk1[0xA], k_spk1[0xB], k_spk1[0xC], k_spk1[0xD], k_spk1[0xE], k_spk1[0xF]);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=16, "%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X                      ", k_spk1[0x10], k_spk1[0x11], k_spk1[0x12], k_spk1[0x13], k_spk1[0x14], k_spk1[0x15], k_spk1[0x16], k_spk1[0x17], k_spk1[0x18], k_spk1[0x19], k_spk1[0x1A], k_spk1[0x1B]);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL); 
   
   y += 20;  */
   
   /// SPOCK 4
   vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=20, "Spock 4");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=25, "%02X %02X %02X %02X %02X %02X %02X %02X", k_spk4[0], k_spk4[1], k_spk4[2], k_spk4[3], k_spk4[4], k_spk4[5], k_spk4[6], k_spk4[7]);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   
   y += 20;
   
   /// SPOCK 5
   vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y+=20, "Spock 5");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=25, "%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X", k_spk5[0], k_spk5[1], k_spk5[2], k_spk5[3], k_spk5[4], k_spk5[5], k_spk5[6], k_spk5[7], k_spk5[8], k_spk5[9], k_spk5[10], k_spk5[11], k_spk5[12], k_spk5[13], k_spk5[14], k_spk5[15]);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   
   SetBottomDialog(0, 1, OnBackToDumpMenu, 1); // Circle
   SetFade();
   
}

void DumpMenu_Test() {
   int t = 0, x = 480/2, y = 120;
   
   vlf_texts[++t] = (VlfText)vlfGuiAddText(x, y, "Work in progress");
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         
         
   //vlfGuiBottomDialog(-1, VLF_DI_ENTER, 1, 0, VLF_DEFAULT, OnBackToDumpMenu);
   //vlfGuiBottomDialog(VLF_DI_ENTER, -1, 1, 0, VLF_DEFAULT, OnBackToDumpMenu);
   //vlfGuiBottomDialog(VLF_DI_ENTER, VLF_DI_ENTER, 1, 0, VLF_DEFAULT, OnTest);
   
   SetBottomDialog(0, 1, OnBackToDumpMenu, 1); // Circle
   
   SetFade();
   
}

void DumpMenu_PreservationInfo() {
   char *multi[] = {
      "This mode saves both ISO9660 volumes (as they are physically",
      "located on the disc) decrypted in one file! The combined ISO is",
      "for preservation only! For a usable ISO, dump 'USER' separately.",
      "",
      "UMDTool reads SYSTEM first, then USER.",
      "Open and close the UMD drive when prompted.",
      "",
      "The ISO, PFI, MKI and log are saved automatically!"
   };
   char *single[] = {
      "",
      "This mode saves the disc's single ISO9660 volume",
      "'USER' as a valid ISO image file for later use.",
      "",
      "The ISO, PFI, MKI and log are saved automatically!"
   };
   char **lines = k_media_format_version == 1 ? multi : single;
   unsigned int count = k_media_format_version == 1 ? sizeof(multi) / sizeof(multi[0]) :
                                                      sizeof(single) / sizeof(single[0]);

   vlf_texts[0] = vlfGuiAddText(480/2, 50, "Full Disc Dump (Preservation Mode)");
   vlfGuiSetTextAlignment(vlf_texts[0], VLF_ALIGNMENT_CENTER);

   for (unsigned int i = 0; i < count; i++) {
      if (!lines[i][0])
         continue;
      vlf_texts[i + 1] = vlfGuiAddText(480/2, 86 + i * 18, lines[i]);
      vlfGuiSetTextAlignment(vlf_texts[i + 1], VLF_ALIGNMENT_CENTER);
      vlfGuiSetTextFontSize(vlf_texts[i + 1], TEXTSIZE_SMALL);
   }

   SetBottomDialog(1, 1, OnBackToDumpMenu, 1);
   //vlfGuiCustomBottomDialog("Continue", "Back", 0, 1, 150, OnBackToDumpMenu);
   SetFade();
}

void DumpMenu(int select) {
   dump_preservation = 0;
   //SetTitle("netplay_plugin", "tex_gameSharing_icon", "%s v%i.%02i", module_info.modname, module_info.modversion[1], module_info.modversion[0]); // gamesharing icon
   
   /// check multi-volume disc and print different menus depending
   char *items_multi[] = { "'SYSTEM' Data", // First volume
                           "'USER' Data", // Second volume
                           "Full Disc (Preservation)", // Both volumes in one ISO
                           "Media Key Index",
                           "Physical Format Info",
                         //"Primary Volume Desc.",
                         //"Test", 
                           "Spock 4/5" };
                     
   char *items_singl[] = { "'USER' Data", // the main and only volume
                           "Full Disc (Preservation)", // USER ISO with PFI, MKI and log
                           "Media Key Index",
                           "Physical Format Info",
                         //"Primary Volume Desc.",
                         //"Test",
                           "Spock 4/5" };
   
   if( k_media_format_version == 1 ) // multi-volume disc
      vlfGuiCentralMenu(sizeof(items_multi) / sizeof(items_multi[0]), items_multi, select, OnDumpMenuSelect, 0, 0);
   else // single-volume disc
      vlfGuiCentralMenu(sizeof(items_singl) / sizeof(items_singl[0]), items_singl, select, OnDumpMenuSelect, 0, 0);
   
   if( vlf_text_description == NULL )
      vlf_text_description = vlfGuiAddText(480/2, 220, "");
       
   SetBottomDialog(1, 1, OnBackToMainMenu, 1);
   SetFade();
}

      
void MEDIA(int page, int mode) { // Media Preview
   //SetTitle("dd_helper.rco", "tex_folder", "%s v%i.%02i", module_info.modname, module_info.modversion[1], module_info.modversion[0]); // folder icon
   
   media_page = page;
   media_mode = mode;
   
   if( mode == 0 ) { // not SFO view mode
      vlfGuiAddEventHandler(PSP_CTRL_RIGHT, -1, OnMediaNext, NULL);
      vlfGuiAddEventHandler(PSP_CTRL_LEFT, -1, OnMediaPrev, NULL);
   }    
   
   int x = 0, y = 0, t = 0;
   
   char b_title[256] = "", b_id[16] = "", b_version[8] = "";
   char sfo[4096] = "";
   
   ////////////////   ////////////////   ////////////////   ////////////////   ////////////////
   
   /// this section is todo when its clear how to read PNG and SFO
   
   char s_icon0[64] = "";
   char s_param[64] = "";
   
   char subfolder[16] = "extracted";
      
   /// define files to load
   switch( page ) {
      case 0: sprintf(s_param, "%s/GAME_PARAM.SFO", subfolder); break;
      case 1: sprintf(s_param, "%s/VIDEO_PARAM.SFO", subfolder); break;
      case 2: sprintf(s_param, "%s/AUDIO_PARAM.SFO", subfolder); break;
      case 3: sprintf(s_param, "%s/UPDATE_PARAM.SFO", subfolder); break;
   }
     
   ////////////////   ////////////////   ////////////////   ////////////////   ////////////////
   
   if( mode == 0 ) { // "menu"
      
      y = 50;
      
      /// Menu test
      vlf_texts[++t] = (VlfText)vlfGuiAddText(480/5*1, y, "GAME");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      if( page == 0 ) {
         vlfGuiSetTextFocus(vlf_texts[t]);
         if( right == NULL) right = (VlfShadowedPicture)vlfGuiAddArrowRight(480-20, 272/2-8);
      }
      
      vlf_texts[++t] = (VlfText)vlfGuiAddText(480/5*2, y, "VIDEO");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      if( page == 1 ) {
         vlfGuiSetTextFocus(vlf_texts[t]);
         if( left == NULL) left = (VlfShadowedPicture)vlfGuiAddArrowLeft(10, 272/2-8);
         if( right == NULL) right = (VlfShadowedPicture)vlfGuiAddArrowRight(480-20, 272/2-8);
      }
      
      vlf_texts[++t] = (VlfText)vlfGuiAddText(480/5*3, y, "AUDIO");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      if( page == 2 ) {
         vlfGuiSetTextFocus(vlf_texts[t]);
         if( left == NULL) left = (VlfShadowedPicture)vlfGuiAddArrowLeft(10, 272/2-8);
         if( right == NULL) right = (VlfShadowedPicture)vlfGuiAddArrowRight(480-20, 272/2-8);
      }
      
      vlf_texts[++t] = (VlfText)vlfGuiAddText(480/5*4, y, "UPDATE");
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      if( page == 3 ) {
         vlfGuiSetTextFocus(vlf_texts[t]);
         if( left == NULL) left = (VlfShadowedPicture)vlfGuiAddArrowLeft(10, 272/2-8);
      }
      
      
      if( page == 0 && GAME == FALSE ) {
         vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2, 272/2-8, "No 'Game' media found.");
         vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         SetBottomDialog(0, 1, OnBackToMainMenu, 1); // Circle only
         CONTENT = 0;
         
      } else if( page == 1 && VIDEO == FALSE ) {
         vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2, 272/2-8, "No 'Video' media found.");
         vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         SetBottomDialog(0, 1, OnBackToMainMenu, 1); // Circle only
         CONTENT = 0;
         
      } else if( page == 2 && AUDIO == FALSE ) {
         vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2, 272/2-8, "No 'Audio' media found.");
         vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         SetBottomDialog(0, 1, OnBackToMainMenu, 1); // Circle only
         CONTENT = 0;
         
      } else if( page == 3 && UPDATE == FALSE ) {
         vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2, 272/2-8, "No 'Update' files found.");
         vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
         SetBottomDialog(0, 1, OnBackToMainMenu, 1); // Circle only
         CONTENT = 0;
         
         
      } else { /// display icon & param
         CONTENT = 1;
         
         /// ICON0.PNG
         switch( page ) {
            case 0: sprintf(s_icon0, "%s/GAME_ICON0.PNG", subfolder); break;
            case 1: sprintf(s_icon0, "%s/VIDEO_ICON0.PNG", subfolder); break;
            case 2: sprintf(s_icon0, "%s/AUDIO_ICON0.PNG", subfolder); break;
            case 3: sprintf(s_icon0, "resources/UPDATE_ICON0.PNG"); break;
         } 
       
       if( DoesFileExist(s_icon0) ) {
            icon0 = (VlfPicture)vlfGuiAddPictureFile(s_icon0, 35, 100); // 20 from left, 100 from top (img is 200x200)
         
         } else { // not found (some discs don't have any)
            switch( page ) { // use defaults
              case 0: sprintf(s_icon0, "tex_default_game_icon"); break; // in system_plugin rco
              case 1: sprintf(s_icon0, "tex_default_video_icon"); break; // in system_plugin rco
              case 2: sprintf(s_icon0, "tex_default_music_icon"); break; // in system_plugin rco
           case 3: sprintf(s_icon0, "tex_default_icon"); break; // in screenshot_plugin rco
            } icon0 = vlfGuiAddPictureResource(page == 3 ? "screenshot_plugin" : "system_plugin", s_icon0, 35, 100); // 20 from left, 100 from top (img is 200x200)
         } 
         
         
         /// Title + ID + version
         SceUID fd = sceIoOpen(s_param, PSP_O_RDONLY, 0);
         if (fd >= 0) {
            int size = sceIoLseek(fd, 0, PSP_SEEK_END);
            sceIoLseek(fd, 0, PSP_SEEK_SET);
            sceIoRead(fd, sfo, size);
            sceIoClose(fd);
            
            x = 200, y = 115;
            
            if( (page == 1 && VIDEO) || (page == 2 && AUDIO) ) 
               y += 13; // so that title is centered (because those don't have any titleID or version to be displayed)
            
            GetSfoStringByKey(sfo, "TITLE", b_title, sizeof(b_title));
            utf8_to_utf16(b_title, widebuffer);
            vlf_texts[++t] = (VlfText)vlfGuiAddTextW(x, y+=0, widebuffer);
            
            GetSfoStringByKey(sfo, "DISC_ID", b_id, sizeof(b_id));
            vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=26, "%s", b_id);         
            vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
            
            GetSfoStringByKey(sfo, "DISC_VERSION", b_version, sizeof(b_version));
            if( b_version[0] != 0 ) { // DISC_VERSION found
               vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x, y+=16, "v%s", b_version);
               vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
            }
            
         }
         
         
         /// custom page control
         /*if( media_pagetotal == 1 ) { // only one page
            vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2, 220, "");  // no text
            
         } else if( page == 0 ) { // first
            vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2, 220, "Press the > button to continue.");    
            
         } else if( page == media_pagetotal ) { // last
            vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2, 220, "Press the < button to go back.");    
            
         } else {
            vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2, 220, "Press the < or > button to navigate.");    
         }
         vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
         vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER); */
         
         AddTriangleAction(++t, "Show More", OnMediaShowMore);
         SetBottomDialog(0, 1, OnBackToMainMenu, 1);
         if( icon0 != NULL ) vlfGuiSetPictureFade(icon0, VLF_FADE_MODE_IN, VLF_FADE_SPEED_FAST, 0);
         
      }
      
      ///custom fade (so that "menu" stays visible)
      vlfGuiSetRectangleFade(0, VLF_TITLEBAR_HEIGHT + 80, 480, 272 - VLF_TITLEBAR_HEIGHT - 80, VLF_FADE_MODE_IN, VLF_FADE_SPEED_FAST, 0, NULL, NULL, 0); // 80
      
   } else { // sfo view
      
      x = 480/2, y = 0, t = 0;
      
      /// print whole PARAM.SFO - thx Flow https://github.com/TheOfficialFloW/Adrenaline/blob/7d382b7837d9d211d830017ba7aee982fa49a8c6/cef/vshctrl/virtualpbpmgr.c#L69
      SceUID fd = sceIoOpen(s_param, PSP_O_RDONLY, 0);
      if (fd >= 0) {
         int size = sceIoLseek(fd, 0, PSP_SEEK_END);
         sceIoLseek(fd, 0, PSP_SEEK_SET);
         sceIoRead(fd, sfo, size);
         sceIoClose(fd);
      
         SFOHeader *header = (SFOHeader *)sfo;
         SFODir *entries = (SFODir *)(sfo + sizeof(SFOHeader));
         
         int i;
         y = 272/2 - VLF_TITLEBAR_HEIGHT - (header->nitems * 16 / 2);
         
         GetSfoStringByKey(sfo, "TITLE", b_title, sizeof(b_title));
         if( strlen(b_title) > 30 )  // adjust everything to left for long titles
            x = 200-8; 
         
         for (i = 0; i < header->nitems; i++) // adjust y for excluded Title Translations (because space, mainly in updater sfo)
            if (strncmp(sfo+header->fields_table_offs+entries[i].field_offs, "TITLE_", 6) == 0) 
               y+=8; 
      
         for (i = 0; i < header->nitems; i++) {   
            if (strncmp(sfo+header->fields_table_offs+entries[i].field_offs, "TITLE_", 6) == 0) 
               continue; // exclude "Title_X" Translations
               
            vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x - 8, y+=16, "%s", sfo + header->fields_table_offs + entries[i].field_offs);
            vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
            vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
            
            if( entries[i].type == 2 ) { // string
               //vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x + 8, y, "%s", sfo + header->values_table_offs + entries[i].val_offs);  
               utf8_to_utf16(sfo + header->values_table_offs + entries[i].val_offs, widebuffer);
               vlf_texts[++t] = (VlfText)vlfGuiAddTextW(x + 8, y, widebuffer);  
            } else if( entries[i].type == 4 ) // number
               vlf_texts[++t] = (VlfText)vlfGuiAddTextF(x + 8, y, "%d", *(int*)(sfo + header->values_table_offs + entries[i].val_offs));  
            else
               vlf_texts[++t] = (VlfText)vlfGuiAddText(x + 8, y, "/"); 
            
            vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
            vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
         }
      } 
      
      //vlfGuiCustomBottomDialog("Back", "Show Less", 1, 0, 150, OnBackToMainMenu); // 150 is distance between (otherwise VLF_DEFAULT)
      SetBottomDialog(0, 1, OnBackToMainMenu, 1); // Circle only
      SetFade();
   }   
   
   ////////////////   ////////////////   ////////////////   ////////////////   ////////////////
   
}

char *GetPspRegionName(int code) { // product-code actually
   switch(code) {
      case 0x1: return "DevelopmentTool";
      case 0x2: return "TestingTool";
      case 0x3: return "Japan (J1)"; // J1
      case 0x4: return "America (UC2)"; // UC2
      case 0x5: return "Europe (CEL)"; // CEL
      case 0x6: return "Korea (KR2)"; // KR2
      case 0x7: return "United Kingdom (CEK)"; // CEK
      case 0x8: return "Mexico (MX2)"; // MX2
      case 0x9: return "Australia (AU3)"; // AU3
      case 0xA: return "Hong-Kong (E12)"; // E12
      case 0xB: return "Taiwan (TW1)"; // TW1
      case 0xC: return "Russia (RU3)"; // RU3
      case 0xD: return "China (CN9)"; // CN9
      case 0xE: return "AVTool";
   }
   return "Unknown"; // "%d", k_region_psp);
}

typedef struct {
   unsigned int starting_data_sector;
   unsigned int end_data_sector;
   unsigned int end_layer_zero_sector;
   unsigned int media_attribute;
   unsigned int layer_count;
   unsigned int layer0_length;
   unsigned int layer1_length;
   unsigned int total_sectors;
   u64 total_size;
   const char *disk_type;
} PfiInfo;

static unsigned int ReadPfiSector(const unsigned char *data) {
   return ((unsigned int)data[0] << 24) | ((unsigned int)data[1] << 16) |
          ((unsigned int)data[2] << 8) | data[3];
}

static PfiInfo GetPfiInfo(void) {
   PfiInfo pfi = {0};
   pfi.starting_data_sector = ReadPfiSector(&k_PFI[0x04]);
   pfi.end_data_sector = ReadPfiSector(&k_PFI[0x08]);
   pfi.end_layer_zero_sector = ReadPfiSector(&k_PFI[0x0C]);
   pfi.media_attribute = (k_PFI[0x10] << 8) | k_PFI[0x11];
   pfi.total_sectors = k_sectors;
   pfi.total_size = (u64)pfi.total_sectors * 0x800;

   // ECMA-365: byte 2 gives the disc type and track path.
   // EndLayerZeroSector is populated for dual-layer OTP only.
   unsigned int disk_structure = k_PFI[0x02];
   unsigned int disk_type = (disk_structure >> 5) & 3;
   unsigned int layer0_end = pfi.end_data_sector;
   if (disk_type == 0) {
      pfi.layer_count = 1;
      pfi.disk_type = "Single Layer";
   } else if (disk_type == 1) {
      pfi.layer_count = 2;
      pfi.disk_type = "Dual Layer (PTP)";
      if (disk_structure & 0x10) {
         pfi.disk_type = "Dual Layer (OTP)";
         layer0_end = pfi.end_layer_zero_sector;
      }
   } else {
      pfi.disk_type = "Unknown";
   }

   if (pfi.layer_count && layer0_end && layer0_end >= pfi.starting_data_sector)
      pfi.layer0_length = layer0_end - pfi.starting_data_sector + 1;

   if (pfi.layer_count == 2 && pfi.layer0_length && k_sectors > 0 && pfi.total_sectors > pfi.layer0_length)
      pfi.layer1_length = pfi.total_sectors - pfi.layer0_length;
   return pfi;
}

static int GetMkiFormatVersion(void) {
   return k_MKI[0x1] ? 2 : (k_MKI[0x2] ? 1 : 0);
}

static int AppendMkiRegions(char *text, const char *label, unsigned char category) {
   int len = sprintf(text, " %s Regions:", label);
   unsigned int seen = 0;

   for (unsigned int i = 0; i < k_MKI[0xC]; i++) {
      const unsigned char *entry = &k_MKI[0x10 + i * 0x18];
      if (entry[7] != 0x80 || (entry[0] & 0xF0) != category)
         continue;

      unsigned int region = 1u << (entry[0] & 0x0F);
      if (seen & region)
         continue;

      const char *code = PrintKeyRegionCode(entry[0]);
      if (strcmp(code, "error") == 0)
         continue;

      len += sprintf(text + len, "%s%s", seen ? ", " : " ", code);
      seen |= region;
   }

   len += sprintf(text + len, "%s\r\n", seen ? "" : " None");
   return len;
}

static void AppendDumpLog(int *length, const char *format, ...) {
   size_t available = sizeof(dump_log_text) - *length;
   if( available <= 1 )
      return;

   va_list args;
   va_start(args, format);
   int written = vsnprintf(dump_log_text + *length, available, format, args);
   va_end(args);
   if( written >= 0 )
      *length += (size_t)written < available ? written : (int)(available - 1);
}

static void AppendDumpLogField(int *length, const char *label, const unsigned char *data, size_t size) {
   const unsigned char *end = memchr(data, 0, size);
   if( end != NULL )
      size = end - data;
   while( size && data[size - 1] == ' ' )
      size--;

   AppendDumpLog(length, " %s: ", label);
   for( size_t i = 0; i < size && (size_t)*length < sizeof(dump_log_text) - 1; ++i )
      dump_log_text[(*length)++] = data[i] < 0x20 || data[i] == 0x7F ? ' ' : data[i];
   AppendDumpLog(length, "\r\n");
}

static void AppendDumpPvdApplicationUse(int *length, const unsigned char *data) {
   unsigned char compact[512];
   size_t used = 0;
   for( size_t i = 0; i < sizeof(compact) && data[i] != 0; ++i ) {
      unsigned char character = data[i];
      if( character < 0x20 || character == 0x7F )
         character = ' ';
      if( character == ' ' && (used == 0 || compact[used - 1] == ' ') )
         continue;
      compact[used++] = character;
   }
   if( used )
      AppendDumpLogField(length, "Application Use", compact, used);
}

static void AppendDumpPvdTime(int *length, const char *label, const unsigned char *data) {
   ScePspDateTime time;
   int offset;
   if( !ParsePvdCreationTime(data, &time, &offset) )
      return;

   int absolute = offset < 0 ? -offset : offset;
   AppendDumpLog(length, " %s: %04d-%02d-%02dT%02d:%02d:%02d.%02d%c%02d:%02d\r\n", label,
                 time.year, time.month, time.day, time.hour, time.minute, time.second,
                 (int)(time.microsecond / 10000), offset < 0 ? '-' : '+', absolute / 60, absolute % 60);
}

static void AppendDumpPvd(int *length, const unsigned char *pvd, const char *volume) {
   AppendDumpLog(length, "\r\nPrimary Volume Descriptor (PVD)%s\r\n", volume);
   if( !pvd[0] ) {
      AppendDumpLog(length, " PVD unavailable for this dump.\r\n");
      return;
   }

   AppendDumpLogField(length, "Standard Identifier", pvd + 1, 5);
   AppendDumpLogField(length, "System Identifier", pvd + 0x08, 32);
   AppendDumpLogField(length, "Volume Identifier", pvd + 0x28, 32);
   AppendDumpLogField(length, "Volume Set Identifier", pvd + 0xBE, 128);
   AppendDumpLogField(length, "Publisher", pvd + 0x13E, 128);
   AppendDumpLogField(length, "Data Preparer", pvd + 0x1BE, 128);
   AppendDumpLogField(length, "Application Identifier", pvd + 0x23E, 128);
   if( pvd[883] >= 0x21 && pvd[883] <= 0x7E )
      AppendDumpPvdApplicationUse(length, pvd + 883);

   u32 sectors;
   u16 block_size;
   memcpy(&sectors, pvd + 0x50, sizeof(sectors));
   memcpy(&block_size, pvd + 0x80, sizeof(block_size));
   AppendDumpLog(length, " Volume Size: %u blocks (%llu bytes)\r\n", sectors,
                 (unsigned long long)sectors * block_size);
   AppendDumpLog(length, " Logical Block Size: %u bytes\r\n", (unsigned int)block_size);
   AppendDumpPvdTime(length, "Created", pvd + 813);
   AppendDumpPvdTime(length, "Modified", pvd + 830);
   AppendDumpPvdTime(length, "Expires", pvd + 847);
   AppendDumpPvdTime(length, "Effective", pvd + 864);
}

static void AppendDumpSfoEntries(int *length, const unsigned char *data, size_t size) {
   const SFOHeader *header = (const SFOHeader *)data;
   if( size < sizeof(*header) || header->signature != 0x46535000 || header->nitems < 0 ||
       (size_t)header->nitems > (size - sizeof(*header)) / sizeof(SFODir) ||
       header->fields_table_offs < sizeof(*header) + (size_t)header->nitems * sizeof(SFODir) ||
       header->fields_table_offs > header->values_table_offs || header->values_table_offs > size ) {
      AppendDumpLog(length, " Invalid SFO header.\r\n");
      return;
   }

   const SFODir *entries = (const SFODir *)(data + sizeof(*header));
   size_t key_size = header->values_table_offs - header->fields_table_offs;
   size_t value_size = size - header->values_table_offs;
   for( int i = 0; i < header->nitems; ++i ) {
      const SFODir *entry = &entries[i];
      if( entry->field_offs >= key_size )
         continue;

      const char *key = (const char *)data + header->fields_table_offs + entry->field_offs;
      if( memchr(key, 0, key_size - entry->field_offs) == NULL )
         continue;

      u32 offset = ((u32)entry->unk4 << 16) | entry->val_offs;
      if( offset > value_size || entry->unk2 > value_size - offset ) {
         AppendDumpLog(length, " %s: Invalid field.\r\n", key);
         continue;
      }

      const unsigned char *value = data + header->values_table_offs + offset;
      if( entry->type == 2 ) {
         AppendDumpLogField(length, key, value, entry->unk2);
      } else if( entry->type == 4 && entry->unk2 == sizeof(u32) ) {
         u32 number;
         memcpy(&number, value, sizeof(number));
         AppendDumpLog(length, " %s: %u\r\n", key, number);
      } else {
         AppendDumpLog(length, " %s: Data (%u bytes)\r\n", key, entry->unk2);
      }
   }
}

static void AppendDumpSfo(int *length) {
   int found = 0;
   for( unsigned int i = 0; i < sizeof(dump_sfo) / sizeof(dump_sfo[0]); ++i ) {
      if( !dump_sfo[i].length )
         continue;
      found = 1;
      AppendDumpLog(length, "\r\n%s\r\n", dump_sfo_files[i].disc_path);
      AppendDumpSfoEntries(length, dump_sfo[i].data, dump_sfo[i].length);
   }
   if( !found )
      AppendDumpLog(length, "\r\nNo SFO data was read.\r\n");
}

void PrepareDumpLog(const char *elapsed_time, int timestamp_result) {
   // Keep the completed dump's metadata available even if the UMD is removed.
   snprintf(dump_log_path, sizeof(dump_log_path), "%s", k_target);
   char *ext = strrchr(dump_log_path, '.');
   if (ext == NULL)
      ext = dump_log_path + strlen(dump_log_path);
   snprintf(ext, sizeof(dump_log_path) - (ext - dump_log_path), ".log");

   char *text = dump_log_text;
   
   ScePspDateTime time;
   sceRtcGetCurrentClockLocalTime(&time);
   int firmware = sceKernelDevkitVersion();

   char username[128] = "";
   int username_result = sceUtilityGetSystemParamString(PSP_SYSTEMPARAM_ID_STRING_NICKNAME,
                                                       username, sizeof(username));
   username[sizeof(username) - 1] = '\0';
   for( char *p = username; *p; p++ ) {
      if( *p == '\r' || *p == '\n' )
         *p = ' ';
   }
   
   PfiInfo pfi = GetPfiInfo();

   int len = 0;
   len += sprintf(text + len, "%s v%i.%02i\r\n", module_info.modname, module_info.modversion[1], module_info.modversion[0]);
   len += sprintf(text + len, "Date: %04i-%02i-%02i %02i:%02i:%02i\r\n", time.year, time.month, time.day, time.hour, time.minute, time.second);
   len += sprintf(text + len, "PSP Model: %s%ig\r\n", k_model < 10 ? "0" : "", k_model + 1);
   len += sprintf(text + len, "Username: %s\r\n", username_result == 0 && username[0] ? username : "Unavailable");
   len += sprintf(text + len, "Region: %s\r\n", GetPspRegionName(k_region_psp));
   len += sprintf(text + len, "Firmware: %i.%i%i\r\n", (firmware & 0xFF000000) >> 24, (firmware & 0x00FF0000) >> 16, (firmware & 0x0000FF00) >> 8);
   len += sprintf(text + len, "Drive Firmware: %.31s\r\n", k_umdfw);
   len += sprintf(text + len, "Spock: %c%c%c%c\r\n", k_spock[3], k_spock[2], k_spock[1], k_spock[0]);

   len += sprintf(text + len, "\r\nDump File: %.1023s\r\n", k_target);
   len += sprintf(text + len, "Dump Size: %llu bytes (%s)\r\n", (unsigned long long)k_sectors_dumped * 0x800, PrintHumanReadable(k_sectors_dumped * 0x800));
   len += sprintf(text + len, "Dump Time: %s\r\n", elapsed_time);
   len += sprintf(text + len, "Dump CRC32: %08X\r\n", k_crc32);
   if (timestamp_result < 0)
      len += sprintf(text + len, "ISO File Timestamps: Could not set (0x%08X)\r\n", (unsigned int)timestamp_result);
   
   len += sprintf(text + len, "\r\nMedia Key Index (MKI)\r\n");
   if (flag_read_mki == DONE) {
      len += sprintf(text + len, " Format Version: %d\r\n", GetMkiFormatVersion());
      len += sprintf(text + len, " Key Entries: %u\r\n", (unsigned int)k_MKI[0xC]);
      len += sprintf(text + len, " Disc MediaType: 0x%X\r\n", (unsigned int)k_media);
      len += sprintf(text + len, " Disc RegionId: 0x%X\r\n", (unsigned int)k_region);
      if (k_media_format_version == 1 && k_sectors_vol0 > 0)
         len += sprintf(text + len, " Volume Transition: 0x%X\r\n", (unsigned int)k_sectors_vol0);
      len += AppendMkiRegions(text + len, "Game", 0x00);
      len += AppendMkiRegions(text + len, "Movie", 0x20);
      len += AppendMkiRegions(text + len, "Audio", 0x10);
   } else {
      len += sprintf(text + len, " Unavailable\r\n");
   }

   len += sprintf(text + len, "\r\nPhysical Format Information (PFI)\r\n");
   len += sprintf(text + len, " DiskType: %s\r\n", pfi.disk_type);
   len += sprintf(text + len, " StartingDataSector: 0x%X\r\n", pfi.starting_data_sector);
   len += sprintf(text + len, " EndDataSector: 0x%X\r\n", pfi.end_data_sector);
   len += sprintf(text + len, " EndLayerZeroSector: 0x%X\r\n", pfi.end_layer_zero_sector);
   len += sprintf(text + len, " MediaAttribute: %X\r\n", pfi.media_attribute);
   if (pfi.layer0_length)
      len += sprintf(text + len, " Layer0 Length: 0x%X\r\n", pfi.layer0_length);
   else
      len += sprintf(text + len, " Layer0 Length: Unavailable\r\n");
   if (pfi.layer1_length)
      len += sprintf(text + len, " Layer1 Length: 0x%X\r\n", pfi.layer1_length);
   else
      len += sprintf(text + len, " Layer1 Length: %s\r\n", pfi.layer_count == 1 ? "/" : "Unavailable");
   len += sprintf(text + len, " Total Sectors: 0x%X\r\n", pfi.total_sectors);
   len += sprintf(text + len, " Total Size: %llu bytes (%s)\r\n", (unsigned long long)pfi.total_size, PrintHumanReadable(pfi.total_size));

   if( dump_log_multi_volume ) {
      AppendDumpPvd(&len, k_dump_log_pvd[0], " - SYSTEM");
      AppendDumpPvd(&len, k_dump_log_pvd[1], " - USER");
   } else {
      AppendDumpPvd(&len, k_dump_log_pvd[0], "");
   }

   AppendDumpSfo(&len);
   dump_log_text[len] = '\0';
   dump_log_length = len;
}

static int SaveDumpLog(void) {
   SceUID fd = sceIoOpen(dump_log_path, PSP_O_CREAT | PSP_O_WRONLY | PSP_O_TRUNC, 0777);
   if (fd < 0)
      return 0;

   int written = sceIoWrite(fd, dump_log_text, dump_log_length);
   int closed = sceIoClose(fd);
   return written == dump_log_length && closed == 0;
}

int OnSaveDumpLog(void *param) {
   if (mode != MENU_DUMP_SUCCESS || dump_preservation || triangle_action_handler != OnSaveDumpLog)
      return VLF_EV_RET_NOTHING;

   int saved = SaveDumpLog();
   if (save_log_status != NULL)
      vlfGuiSetText(save_log_status, saved ? "Logfile saved!" : "Could not save log!");
   if (!saved)
      return VLF_EV_RET_REMOVE_EVENT;

   if (vlf_texts[triangle_action_text_index] != NULL)
      vlf_texts[triangle_action_text_index] = (VlfText)vlfGuiRemoveText(vlf_texts[triangle_action_text_index]);
   if (triangle_action_icon != NULL) {
      vlfGuiRemoveShadowedPicture(triangle_action_icon);
      triangle_action_icon = NULL;
   }
   triangle_action_handler = NULL;
   return VLF_EV_RET_REMOVE_EVENT | VLF_EV_RET_REMOVE_HANDLERS;
}

void INFO() { // System Information
   //SetTitle("video_plugin_videotoolbar.rco", "tex_help_bar_icon", "%s v%i.%02i", module_info.modname, module_info.modversion[1], module_info.modversion[0]); // questionmark icon
   
   int y = 50, t = 0;
   
   /// Generation
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "PSP Model");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
		
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s%ig", k_model < 10 ? "0" : "", k_model + 1);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);



   /// Region
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Region");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
  
   vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2 + 8, y, GetPspRegionName(k_region_psp));
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);



   /// Firmware
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Firmware");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
  
   int firmware = sceKernelDevkitVersion();
  
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%i.%i%i", (firmware & 0xFF000000) >> 24, (firmware & 0x00FF0000) >> 16, (firmware & 0x0000FF00) >> 8);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);


   y+=12;
   

   /// Spock
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Spock");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
		
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%c%c%c%c", k_spock[3], k_spock[2], k_spock[1], k_spock[0]);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);



   /// UMD Firmware
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Drive Firmware");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
  
   vlf_texts[++t] = vlfGuiAddText(480/2 + 8, y, k_umdfw); // full string
   //vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", k_lpnver); // version "A.XYZ" only
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
  
  
   //y+=12;
      
   /// Ata Ahb Revision Id
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Ata Ahb Revision ID");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
  
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "0x%08X", k_revid);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);



   /// Ata Ahb Device Status
   /*vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Ata Ahb Device Status");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
  
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "0x%08X", k_devstat);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);*/
  
  

   ///  Mgr Hw Version ( Magic Gate 
   /*vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Mgr Hw Version");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
  
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "0x%08X", k_mgrhwver);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);*/
	 

   
   u64 free_bytes;
   int result = ReadMemoryStickFreeSpace(&free_bytes);
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=32, "Free Space");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);

   vlf_texts[++t] = vlfGuiAddText(480/2 + 8, y, result >= 0 ? PrintHumanReadable(free_bytes) : "Unavailable");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);

   SetBottomDialog(0, 1, OnBackToMainMenu, 1); // only Circle
   SetFade();
}

void PVD() { // Primary Volume Descriptor
   //SetTitle("update_plugin.rco", "tex_update_icon", "%s v%i.%02i", module_info.modname, module_info.modversion[1], module_info.modversion[0]);
   
   int y = 30, t = 0;
   char buf[256];
   
   //// //// //// //// //// //// //// //// //// //// //// //// //// //// 

   if( flag_read_pvd == ERROR ) {
      //SetStatus(1, 0, 240, 120, VLF_ALIGNMENT_CENTER, "PVD could not be read.");
      vlf_texts[1] = vlfGuiAddTextF(480/2, 272/2, "PVD could not be read.");
      vlfGuiSetTextAlignment(vlf_texts[1], VLF_ALIGNMENT_CENTER);
      
      SetBottomDialog(0, 1, OnBackToMainMenu, 1);
      SetFade();
      return;
   }
   
   //// //// //// //// //// //// //// //// //// //// //// //// //// //// 
   
   /// Standard Identifier 
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Standard Identifier");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", &k_pvd[1]);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// System Identifier 
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "System Identifier");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   strncpy(buf, &k_pvd[0x8], 0x20);
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", buf); // "PSP_GAME" / "UMD_VIDEO" / "UMD_AUDIO"
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// Volume 
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Volume Identifier");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   strncpy(buf, &k_pvd[0x28], 0x20);
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", buf);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// Publisher
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Publisher");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   strncpy(buf, &k_pvd[0x13E], 0x80);
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", buf);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// Data Preparer
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Data Preparer");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   strncpy(buf, &k_pvd[0x1BE], 0x80);
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", buf);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// Sectors / FileSize
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "File Size");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   //vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "0x%X", *(int*)&k_pvd[0x50]); // sectors
   //vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%d bytes", *(int*)&k_pvd[0x50] * 0x800); // bytes 
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", PrintHumanReadable(*(int*)&k_pvd[0x50] * 0x800)); // nice
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// Creation Date
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Creation Date");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", k_pvd_datetime);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   y+=8;
   
   
   // // // General // // // // // // // // // //
      
   /// Files
   /*vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "No. of Files");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "/", 0);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// Folders
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "No. of Folders");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "/", 0);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   y+=8;
   */
   
   // // // "Application used" // // // // // // // // // //
   
   /// ID
   /*vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "ID");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", k_pvd_titleid);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   /// KEY
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "KEY");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", k_pvd_key);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   /// CAT
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "CAT");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", k_pvd_cat);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);*/
   
   
   y+=10;
   
   vlf_texts[++t] = vlfGuiAddTextF(480/2 - 8, y+=20, "%s | %s | %s", k_pvd_titleid, k_pvd_key, k_pvd_cat);
   vlfGuiSetTextFontSize(vlf_texts[t], 0.75f);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   
   
   //// //// //// //// //// //// //// //// //// //// //// //// //// //// 
   
   SetBottomDialog(0, 1, OnBackToMainMenu, 1);
   SetFade();
}
   
void MKI(int page) { // Media Key Index
   //SetTitle("system_plugin_fg.rco", "tex_hold", "%s v%i.%02i", module_info.modname, module_info.modversion[1], module_info.modversion[0]);
   
   int y = 0, t = 0, i = 0, j = 0;
 
   mki_page = page;
     
   
   if( page == 0 ) { // "left page"
   
      vlfGuiAddEventHandler(PSP_CTRL_RIGHT, -1, OnMkiChangePage, NULL);
     
     if( right == NULL) 
        right = (VlfShadowedPicture)vlfGuiAddArrowRight(480-20, 272/2-8);
     
     int game_entries = 0; 
     int audio_entries = 0; 
     int movie_entries = 0; 
     if( k_MKI[0xC] != 0 ) { // there are Entries
       for(i = 0, j = 0x10; i < k_MKI[0xC]; i++, j+=0x18) { // loop entries
         if( k_MKI[j+7] == 0x80 ) { // content keys only
            if( (k_MKI[j] & 0xF0) == 0x00 ) game_entries++;
            if( (k_MKI[j] & 0xF0) == 0x10 ) audio_entries++;
            if( (k_MKI[j] & 0xF0) == 0x20 ) movie_entries++;
         }
       }
     }
      
     /// calc start position so everything is centered
     y = (272 - (k_media_format_version ? 20 : 0) - 60 - (game_entries ? 20 : 0) - (audio_entries ? 20 : 0) - (movie_entries ? 20 : 0) - 80) / 2;
      
      
         
     /// Format Version
     vlf_texts[t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "Format Version");
     vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
     vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);

      /***************************************************
        00 00 00 00  -> ver 0
        00 00 01 00  -> ver 1 (means extra volume info)
        00 01 00 00  -> ver 2 (not seen on disc yet)
      ***************************************************/
      
     vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2 + 8, y, "%d", GetMkiFormatVersion());
     vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
     vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
      
      
     /// Extra Info (when Format Version > 0)
     if( k_media_format_version ) { // two volumes
       vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "Volume Transition");
       vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
       vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
        
       int offset = 0x10 + k_MKI[0xC] * 0x18 + 0x10; // skip header + skip Entries + skip key 
       vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2 + 8, y, "0x%X", (*(int*)&k_MKI[offset])); // SYSTEM extent / USER start sector
       vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
       vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
     }
      
      
     /// Entries
     vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "Key Entries");
     vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
     vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
      
     vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2 + 8, y, "%d", k_MKI[0xC]);
     vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
     vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);

      
     y+=10;
     
     
     /// MediaType
     vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "Disc MediaType");
     vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
     vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
      
     vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2 + 8, y, "0x%X", k_media); // eg: Game & Movie = 0x30, Game & Audio & Movie = 0x70
     vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
     vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);


     /// RegionId
     vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "Disc RegionId"); // same as MediaAtribute in PFI
     vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
     vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
      
     vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2 + 8, y, "0x%X", k_region); // eg: 0x05 (MX2) & 0x06 (AU3) = 0x07
     vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
     vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);

      
     y+=10;
 
     
     int newline = 1; // 
     char text[256] = {0};
      
     /// Game Regions
     if( game_entries ) {
        vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "Game Region");
        vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
        vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
        
         memset(text,0,sizeof(text)); // clear
         for(i = 0, newline = 1, j = 0x10; i < k_MKI[0xC] && t < vlf_text_items; i++, j+=0x18) { // loop entries
           if( k_MKI[j+7] == 0x80 && (k_MKI[j] & 0xF0) == 0x00 ) // GAME
             snprintf(text + strlen(text), 256 - strlen(text), "%s, ", (game_entries > 2 ? PrintKeyRegionCode(k_MKI[j]) : PrintKeyRegion(k_MKI[j]))); // if more than 2 then only print the short codes for regions (J1, UC2, ...)
          if( strlen(text) > 26 && newline ) { strcat(text, "\n"); newline = 0; } // if too much to fit in one row then newline
         } if( strlen(text) >= 2) text[strlen(text) - 2] = '\0';
         
        vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2 + 8, y, "%s", text);
        vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
        vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
        
        if( game_entries > 6 ) y += 20; 
     }
      
     /// Audio Regions
     if( audio_entries ) {
        vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "Audio Region");
        vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
        vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
        
        memset(text,0,sizeof(text)); // clear
         for(i = 0, newline = 1, j = 0x10; i < k_MKI[0xC] && t < vlf_text_items; i++, j+=0x18) { // loop entries
           if( k_MKI[j+7] == 0x80 && (k_MKI[j] & 0xF0) == 0x10 ) // AUDIO
             snprintf(text + strlen(text), 256 - strlen(text), "%s, ", (audio_entries > 2 ? PrintKeyRegionCode(k_MKI[j]) : PrintKeyRegion(k_MKI[j])));
          if( strlen(text) > 26 && newline ) { strcat(text, "\n"); newline = 0; }
         } if( strlen(text) >= 2) text[strlen(text) - 2] = '\0';
         
        vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2 + 8, y, "%s", text);
        vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
        vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
        
        if( audio_entries > 6 ) y += 20; 
     }
      
     /// Movie Regions
     if( movie_entries ) {
        vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "Movie Region");
        vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
        vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
         
        memset(text,0,sizeof(text)); // clear
         for(i = 0, newline = 1, j = 0x10; i < k_MKI[0xC] && t < vlf_text_items; i++, j+=0x18) { // loop entries
           if( k_MKI[j+7] == 0x80 && (k_MKI[j] & 0xF0) == 0x20 ) // MOVIE
             snprintf(text + strlen(text), 256 - strlen(text), "%s, ", (movie_entries > 2 ? PrintKeyRegionCode(k_MKI[j]) : PrintKeyRegion(k_MKI[j])));
         if( strlen(text) > 26 && newline ) { strcat(text, "\n"); newline = 0; }
        } if( strlen(text) >= 2) text[strlen(text) - 2] = '\0';
         
        vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2 + 8, y, "%s", text);
        vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
        vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
        
        if( movie_entries > 6 ) y += 20; 
     }
   
   
   } else { // "right" page
   
      vlfGuiAddEventHandler(PSP_CTRL_LEFT, -1, OnMkiChangePage, NULL);
     
      if( left == NULL) 
        left = (VlfShadowedPicture)vlfGuiAddArrowLeft(10, 272/2-8);

      
      /// calculate height of items 
      int main_entries = 0; 
      /* if( k_MKI[0xC] != 0 ) { // there are Entries
        for(i = 0, j = 0x10; i < k_MKI[0xC]; i++, j+=0x18) { // loop entries
          if( k_MKI[j+7] == 0x80 ) { // none other
            main_entries++;
          }
        }
      } */
      main_entries = k_MKI[0xC]; // display all keys instead
        
      /// Title
      vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2, 45, "Media Key Index  (%d Entries)", main_entries);
      vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
      
      icon = vlfGuiAddPictureResource("system_plugin_fg.rco", "tex_hold", 480/2 - (main_entries > 9 ? 145 : 140), 50);
      
      
      /// Entries
      char text[2048] = {0};
      memset(text,0,sizeof(text)); // clear
      for(i = 0, j = 0x10; i < k_MKI[0xC] && t < vlf_text_items; i++, j+=0x18) { // loop entries
        //if( k_MKI[j+7] == 0x80 ) { 
          snprintf(text + strlen(text), 2048 - strlen(text), "%02X %02X %02X %02X   %02X %02X %02X %02X      %s (%s)\n", k_MKI[j], k_MKI[j+1], k_MKI[j+2], k_MKI[j+3], k_MKI[j+4], k_MKI[j+5], k_MKI[j+6], k_MKI[j+7], (k_MKI[j+7] == 0x80 ? PrintKeyCategory(k_MKI[j]) : "Key"), (k_MKI[j+7] == 0x80 ? PrintKeyRegionCode(k_MKI[j]) : "?")); 
        //}
      } if( strlen(text) >= 1) text[strlen(text) - 1] = '\0';
      vlf_texts[++t] = vlfGuiAddText(60, 80, text); // 
      vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
      if( main_entries > 9 ) // aka more than 9 rows then add scrollfield
        vlfGuiSetTextScrollBar(vlf_texts[t], 40); // height not working like that?!
        
   }
   
   //////////////////////////////////////////////////////////////////////////////////////////////

   if( STATUS_UMD && STATUS_MST ) 
      vlfGuiCustomBottomDialog("Dump to File", "Back", 0, 1, 150, OnBackToMainMenu); // 150 is distance between (otherwise VLF_DEFAULT)
   else 
      SetBottomDialog(0, 1, OnBackToMainMenu, 1);
   
   SetFade();
}

void DKI() { // Device Key Index
   //SetTitle("system_plugin_fg.rco", "tex_hold", "%s v%i.%02i", module_info.modname, module_info.modversion[1], module_info.modversion[0]);
   
   int t = 0, i = 0, j = 0;
   
   /***********************************************
     21 00 00 00 -> "region_code" (Video - UC2)
     00 00 00 80 -> "media_type"
   ***********************************************/
   
   /// calculate height of items 
   int main_entries = 0; 
   for(i = 0, j = 0x8; ; i++, j+=0x8) { // loop entries
      if( k_DKI[j+7] == 0x80 /*&& (k_DKI[j] & 0xF0) != 0x30 && (k_DKI[j] & 0xF0) != 0x40*/ ) { // none other and unknown types (00 00 00 80 is the "media_type" / "media_format_type")
         main_entries++;
      } else break;
   }
      
   /// Title
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2, 45, "Device Key Index  (%d Entries)", main_entries);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_CENTER);
   //int textwidth = 0;
   //vlfGuiGetTextSize(vlf_texts[t], textwidth, NULL); // not working?
   icon = vlfGuiAddPictureResource("system_plugin_fg.rco", "tex_hold", 480/2 - 150, 50);

   
   /// Entries
   char text[2048] = {0};
   memset(text,0,sizeof(text)); // clear
   for(i = 0, j = 0x8; i < main_entries && t < vlf_text_items; i++, j+=0x8) { // loop entries
      if( k_DKI[j+7] == 0x80 /*&& (k_DKI[j] & 0xF0) != 0x30 && (k_DKI[j] & 0xF0) != 0x40*/ ) { // only print if its known media (and not unknown 0x30 or 0x40 type)
         snprintf(text + strlen(text), 2048 - strlen(text), "%02X %02X %02X %02X   %02X %02X %02X %02X      %s (%s)\n", k_DKI[j], k_DKI[j+1], k_DKI[j+2], k_DKI[j+3], k_DKI[j+4], k_DKI[j+5], k_DKI[j+6], k_DKI[j+7], PrintKeyCategory(k_DKI[j]), PrintKeyRegionCode(k_DKI[j])); 
      }
   } if( strlen(text) >= 1) text[strlen(text)-1] = '\0';
   vlf_texts[++t] = vlfGuiAddText(60, 80, text);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   if( main_entries > 9 ) // aka more than 9 rows then add scrollfield
      vlfGuiSetTextScrollBar(vlf_texts[t], 40); // because crash when text is not as high as the height value
   
   
   SetBottomDialog(0, 1, OnBackToMainMenu, 1);
   SetFade();
}
   
void PFI() { // Physical Format Information
   int y = 20, t = 0;
 
   /****************************************************************************************************************************
   https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntddcdvd/ns-ntddcdvd-_dvd_layer_descriptor
   
   
   StartingDataSector

      Specifies the first block that contains user data. This member can have one of the following values:
      
      Value     Meaning
      0x30000 	An initial block value of 0x30000 indicates that the media type is DVD-ROM or DVD-R/-RW 
      0x31000 	An initial block value of 0x30000 indicates that the media type is DVD-RAM or DVD+RW 


   EndDataSector

      Specifies the last sector of the user data in the last layer of the media.


   EndLayerZeroSector

      Specifies the last sector of the user data in layer zero. 
	  If this media does not use the opposite track path method and contains multiple layers, this value is set to zero.

   ******************************************************************************************************************************/
   
   PfiInfo pfi = GetPfiInfo();
      
   /// DiskType
   vlf_texts[t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "DiskType");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);

   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", pfi.disk_type);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
      
   
   /// StartingDataSector
   vlf_texts[++t] = (VlfText)vlfGuiAddText(480/2 - 8, y+=20, "StartingDataSector");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   vlf_texts[++t] = (VlfText)vlfGuiAddTextF(480/2 + 8, y, "0x%X", pfi.starting_data_sector);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// EndDataSector
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "EndDataSector");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);

   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "0x%X", pfi.end_data_sector);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// EndLayerZeroSector
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "EndLayerZeroSector");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "0x%X", pfi.end_layer_zero_sector);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
   
   
   /// MediaAttribute
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "MediaAttribute");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%X", pfi.media_attribute);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);

   
   y+=12;
   
   
   /// L0 ( todo get via Cmd instead? ) 
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Layer0 Length");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   if (pfi.layer0_length)
      vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "0x%X", pfi.layer0_length);
   else
      vlf_texts[++t] = vlfGuiAddText(480/2 + 8, y, "Unavailable");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
      
   
   /// Layer1
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Layer1 Length");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   if (pfi.layer1_length)
      vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "0x%X", pfi.layer1_length);
   else
      vlf_texts[++t] = vlfGuiAddText(480/2 + 8, y, pfi.layer_count == 1 ? "/" : "Unavailable");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);
      
   
   /// Total Sectors
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Total Sectors");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
   
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "0x%X", pfi.total_sectors);
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);


   /// Total Size
   vlf_texts[++t] = vlfGuiAddText(480/2 - 8, y+=20, "Total Size");
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_RIGHT);
      
   vlf_texts[++t] = vlfGuiAddTextF(480/2 + 8, y, "%s", PrintHumanReadable(pfi.total_size));
   vlfGuiSetTextFontSize(vlf_texts[t], TEXTSIZE_SMALL);
   vlfGuiSetTextAlignment(vlf_texts[t], VLF_ALIGNMENT_LEFT);

   
   
   if( STATUS_UMD && STATUS_MST ) 
      vlfGuiCustomBottomDialog("Dump to File", "Back", 0, 1, 150, OnBackToMainMenu); // 150 is distance between (otherwise VLF_DEFAULT)
   else 
      SetBottomDialog(0, 1, OnBackToMainMenu, 1);
   
   SetFade();
}


/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

/**   Handlers **/

int OnReset() {
   flag_reset = START;
   return VLF_EV_RET_NOTHING;
}

int OnChangeBackground() {
   
   // vlfGuiSetBackgroundPlane(0xFF000000); // black
   
   /// random from 01-12.bmp
   /*int new = -1;
   static int no = -1;
   do {
      new = rand() % 12; // 0 to 11
   } while( new == no );
   no = new;
   vlfGuiSetBackgroundIndex(no); 
   // SetBackgroundColor(no); // workaround via reading from flash0 and setting with buffer manually
   */
      
   /// 01-12.bmp & 13-27.bmp in order
   /*static int max = 30;
   background++;
   if( background > max ) 
      background = 1;
   int ret = vlfGuiSetBackgroundIndex(background);
   if( ret < 0 ) { // errors when 13-27 on 1000 model
      background = 1;
      vlfGuiSetBackgroundIndex(1);
      max = 12; 
   }*/
   
   /// 01-12.bmp & 13-27.bmp in order + 0 = Black
   static int max = 30;
   background++; // initial value -1 so that black is first when pressing select
   if( background > max ) 
      background = 0;
   if( background == 0 ) 
      vlfGuiSetBackgroundPlane(0xFF000000); // black
   else {
      int ret = vlfGuiSetBackgroundIndex(background);
      if( ret < 0 ) { // errors when 13-27 on 1000 model
         vlfGuiSetBackgroundPlane(0xFF000000); // black
         background = 0;
         max = 12;
      }
   } 
   
   /// totally random (but single color)
   //vlfGuiSetBackgroundPlane(rand()); // 0xXXBBGGRR
   
   return VLF_EV_RET_NOTHING;
}

static void OpenSystemDumpSummary(void) {
   flag_patch_spock9 = UNPATCH;
   if (k_first_lba > 0) { // USER volume mounted
      mode = MENU_DUMP_SYSTEM_SWAP;
      DumpMenu_Swap();
   } else {
      mode = MENU_DUMP_SUMMARY;
      DumpMenu_Check();
   }
}

int OnDumpMenuSelect(int select) {
   selitem = select; // backup currently selected option
   
   SetWaitIcon(1);

   int multi_volume = k_media_format_version == 1;
   int needs_fingerprint = multi_volume &&
      (select == 2 || (select == 0 && k_first_lba > 0) || (select == 1 && k_first_lba == 0));
   if( needs_fingerprint && (flag_validate != DONE || !CaptureSwapDiscFingerprint()) ) {
      SetWaitIcon(0);
      return VLF_EV_RET_NOTHING;
   }

   if( flag_validate == DONE && select >= 0 && select <= (multi_volume ? 2 : 1) )
      BeginDumpLogMetadata(multi_volume);

   if( select == (multi_volume ? 2 : 1) ) {
      if( flag_validate == DONE ) {
         ResetScreen();
         vlfGuiCancelBottomDialog();
         mode = MENU_DUMP_PRESERVATION_INFO;
         DumpMenu_PreservationInfo();
      }
      SetWaitIcon(0);
      return VLF_EV_RET_NOTHING;
   }

   if( multi_volume ) {
      switch( select ) {
         case 0: // SYSTEM volume
            if( flag_validate == DONE ) {
               dump_preservation = 0;
               ResetScreen();
               vlfGuiCancelBottomDialog();
               OpenSystemDumpSummary();
            } break;

         case 1: // USER volume
            if( flag_validate == DONE ) { // SFO not read in yet!
               ResetScreen();
               vlfGuiCancelBottomDialog();
               mode = MENU_DUMP_SUMMARY; // mode = MENU_DUMP_USER;
               flag_patch_spock9 = PATCH;
               if( k_first_lba == 0 ) { // SYSTEM volume mounted
                  mode = MENU_DUMP_USER_SWAP;
                  DumpMenu_Swap();
               } else DumpMenu_Check();
            } break;
         
         case 3: // MKI
            if( flag_read_mki == DONE ) {
               ResetScreen();
               vlfGuiCancelBottomDialog();
               mode = MENU_DUMP_MKI;
               DumpMenu_Mki(0);
            } break;
            
         case 4: // PFI
            if( flag_read_pfi == DONE ) {
			   ResetScreen();
               vlfGuiCancelBottomDialog();
               mode = MENU_DUMP_PFI;
               DumpMenu_Pfi(0);
            } break;
         
         /* case 5: // RAW
            ResetScreen();
            vlfGuiCancelBottomDialog();
            mode = MENU_DUMP_RAW;
            DumpMenu_Test();
            break; */
            
         case 5: // SPOCK 
            ResetScreen();
            vlfGuiCancelBottomDialog();
            mode = MENU_DUMP_SPOCK;
            DumpMenu_Spock();
            break;
         
      }
      
   } else { // Single-volume disc
      switch( select ) {
         case 0: // USER volume
            if( flag_validate == DONE ) {
               ResetScreen();
               vlfGuiCancelBottomDialog();
               mode = MENU_DUMP_SUMMARY;
               DumpMenu_Check();
            } break;
            
         case 2: // MKI
            if( flag_read_mki == DONE ) {
               ResetScreen();
               vlfGuiCancelBottomDialog();
               mode = MENU_DUMP_MKI;
               DumpMenu_Mki(0);
            } break;
            
         case 3: // PFI
            if( flag_read_pfi == DONE ) {
			   ResetScreen();
               vlfGuiCancelBottomDialog();
               mode = MENU_DUMP_PFI;
               DumpMenu_Pfi(0);
            } break;
         
         /* case 3: // RAW
            ResetScreen();
            vlfGuiCancelBottomDialog();
            mode = MENU_DUMP_RAW;
            DumpMenu_Test();
            break; */
            
         case 4: // SPOCK
            ResetScreen();
            vlfGuiCancelBottomDialog();
            mode = MENU_DUMP_SPOCK;
            DumpMenu_Spock();
            break;
            
      }
   }
   
   SetWaitIcon(0);

   return VLF_EV_RET_NOTHING;
}

int OnCheck(int enter) {
   SetWaitIcon(1);

   if( enter ) { // Confirm pressed
      ResetScreen();
      vlfGuiCancelBottomDialog();
      DumpMenu_Summary(); // it was a warning only
   }
   
   if( !enter ) { // Back pressed
      OnBackToDumpMenu(0);
   }
      
   SetWaitIcon(0);

   return VLF_EV_RET_NOTHING;
}

int OnMediaShowMore(void *param) {
   if (mode == MENU_CONT && media_mode == 0) {
      ResetScreen();
      vlfGuiCancelBottomDialog();
      MEDIA(media_page, 1);
   }
   return VLF_EV_RET_NOTHING;
}

int OnMediaNext(void *param) {
   if( media_page < 3 ) { // media_pagetotal
      media_page++;
      ResetScreen();
      vlfGuiCancelBottomDialog();
      MEDIA(media_page, 0);
   } return VLF_EV_RET_NOTHING;
}

int OnMediaPrev(void *param) {
   if( media_page > 0 ) {
      media_page--;
      ResetScreen();
      vlfGuiCancelBottomDialog();
      MEDIA(media_page, 0);
   } return VLF_EV_RET_NOTHING;
}

int OnMkiChangePage(void *param) {
   mki_page = 1 - mki_page; 
   ResetScreen();
   vlfGuiCancelBottomDialog();
   MKI(mki_page);
   return VLF_EV_RET_NOTHING;
}

int OnDumpInProgress(int enter) {
   SetWaitIcon(1);   
   
   if( !enter ) { // Back pressed
      ResetScreen();
      vlfGuiCancelBottomDialog();
      flag_dump_umd = ABORT;
      DumpAborted();
   }

   SetWaitIcon(0);

   return VLF_EV_RET_NOTHING;
}

int OnDumpSuccess(int enter) {
   SetWaitIcon(1);
   ResetScreen();
   vlfGuiCancelBottomDialog();
   if (STATUS_UMD) {
      mode = MENU_DUMP;
      DumpMenu(selitem);
   } else {
      mode = MENU_MAIN;
      MainMenu(0);
   }
   SetWaitIcon(0);
   return VLF_EV_RET_NOTHING;
}

int OnDumpAborted(int enter) { 
   SetWaitIcon(1);

   if( enter ) { // Confirm pressed
      ResetScreen();
      vlfGuiCancelBottomDialog();
      mode = MENU_DUMP;
      DumpMenu(selitem);
   }
   
   if( !enter ) { // Back pressed
      ResetScreen();
      vlfGuiCancelBottomDialog();
      mode = MENU_DUMP;
      DumpMenu(selitem);
   }   
   
   SetWaitIcon(0);

   return VLF_EV_RET_NOTHING;
}

int OnDumpFailed(int enter) {
   SetWaitIcon(1);

   if( enter ) { // Confirm pressed
      ResetScreen();
      vlfGuiCancelBottomDialog();
      if( STATUS_UMD ) {
         mode = MENU_DUMP;
         DumpMenu(selitem);
      } else { // in case UMD removed
         mode = MENU_MAIN;
         MainMenu(0);
      }
   }   
   
   if( !enter ) { // Back pressed
      ResetScreen();
      vlfGuiCancelBottomDialog();
      if( STATUS_UMD ) {
         mode = MENU_DUMP;
         DumpMenu(selitem);
      } else { // in case UMD removed
         mode = MENU_MAIN;
         MainMenu(0);
      }
   }   
   
   SetWaitIcon(0);

   return VLF_EV_RET_NOTHING;
}

int OnBackToDumpMenu(int enter) {
   if( umd_suspending || umd_resume_done != umd_resume_generation )
      return VLF_EV_RET_NOTHING;

   SetWaitIcon(1);

   if( enter ) { // Confirm pressed
      switch( mode ) {
         case MENU_DUMP_PRESERVATION_INFO:
            ResetScreen();
            vlfGuiCancelBottomDialog();
            dump_preservation = 1;
            if( DUMP_FULL ) {
               OpenSystemDumpSummary();
            } else {
               mode = MENU_DUMP_SUMMARY;
               DumpMenu_Check();
            }
            break;

         case MENU_DUMP_SUMMARY: 
            ResetScreen();
            vlfGuiCancelBottomDialog();
            mode = MENU_DUMP_PROGRESS;
            k_full_stage = DUMP_FULL ? 1 : 0; // full dump = SYSTEM volume now, USER volume after the swap
            dump_started_at = sceKernelGetSystemTimeWide();
            dump_show_details = 0;
            snprintf(dump_output_path, sizeof(dump_output_path), "%s%s%s.iso", k_targetpath, k_targetname, DUMP_SUFFIX);
            StartDumpStage();
            break;
            
         case MENU_DUMP_MKI: 
            ResetScreen();
            vlfGuiCancelBottomDialog();
            flag_dump_mki = START;
            DumpMenu_Mki(1);
            break;
            
         case MENU_DUMP_PFI: 
            ResetScreen();
            vlfGuiCancelBottomDialog();
            flag_dump_pfi = START;
            DumpMenu_Pfi(1);
            break;
            
         case MENU_DUMP_SPOCK: 
            flag_read_spk = NOTRUN;
            break;
      }
   }
   
   /// special case for dump shortcuts
   if( !enter && (mode == MENU_MKI || mode == MENU_PFI) ) { // Back pressed -> we came from MKI() / PFI() 
      switch( mode ) {
         case MENU_MKI: 
            ResetScreen();
            vlfGuiCancelBottomDialog();
            MKI(mki_page); // 0
            break;
            
         case MENU_PFI: 
            ResetScreen();
            vlfGuiCancelBottomDialog();
            PFI();
            break;
      } 
      SetWaitIcon(0);
      return VLF_EV_RET_NOTHING;     
   } 
   
   if( !enter ) { // Back pressed
      ResetScreen();
      vlfGuiCancelBottomDialog();
      if( k_full_stage == 2 ) sceIoRemove(k_temptarget); // cancelled full dump, delete .part file
      k_full_stage = 0;
      mode = MENU_DUMP;
      flag_patch_spock9 = UNPATCH;
      DumpMenu(selitem); // todo
   }
      
   SetWaitIcon(0);

   return VLF_EV_RET_NOTHING;
}

static void ShowMetadataDumpResult(void) {
   if( metadata_dialog_page == MENU_MAIN )
      return;

   int pfi = metadata_dialog_page == MENU_PFI;
   int result = pfi ? flag_dump_pfi : flag_dump_mki;
   if( metadata_dialog_has_storage && (result == START || result == INPROGRESS) )
      return;

   const char *type = pfi ? "PFI" : "MKI";
   char message[512];
   if( !metadata_dialog_has_storage )
      snprintf(message, sizeof(message), "Could not save %s.\nNo Memory Stick inserted.", type);
   else if( result == DONE )
      snprintf(message, sizeof(message), "The %s was saved to:\n\n%s", type, k_metadata_dump_path);
   else
      snprintf(message, sizeof(message), "Could not save the %s file.", type);

   SetWaitIcon(0);
   vlfGuiMessageDialog(message, VLF_MD_TYPE_NORMAL | VLF_MD_BUTTONS_NONE);
   metadata_dialog_page = MENU_MAIN;
}

int OnBackToMainMenu(int enter) {
   if( metadata_dialog_page != MENU_MAIN ||
       (enter && (umd_suspending || umd_resume_done != umd_resume_generation)) )
      return VLF_EV_RET_NOTHING;

   if( enter && (mode == MENU_PFI || mode == MENU_MKI) ) {
      metadata_dialog_page = mode;
      metadata_dialog_has_storage = STATUS_MST;
      if( metadata_dialog_has_storage ) {
         SetWaitIcon(1);
         if( mode == MENU_PFI )
            flag_dump_pfi = START;
         else
            flag_dump_mki = START;
      }
      return VLF_EV_RET_NOTHING;
   }

   SetWaitIcon(1); 
   
   if( enter ) { // Confirm pressed
      if( mode == MENU_PVD && STATUS_MST ) {
         flag_dump_pvd = START; // trigger PVD dump
      }
   }
   
   if( !enter ) { // Back pressed
      if( mode == MENU_DUMP ){
         mode = MENU_MAIN;
         selitem = 0; // was re-used by dump menu so reset
         
      } else if( mode == MENU_CONT ) {
         if( media_mode ) { // only exit advanced param view
            ResetScreen();
            vlfGuiCancelBottomDialog();
            MEDIA(media_page, 0);  // bakc to icon view
            
         } else {
            mode = MENU_MAIN;
            
         }
 
      } else { 
         mode = MENU_MAIN; 
      }
      
   /// pageing doesn't work on newer firmwares (works on 5.00 M33 still..)
   //   vlfGuiNextPageControl(NULL); // We'll assign the pages to nothing first
   //   vlfGuiPreviousPageControl(NULL);
   //   vlfGuiCancelPreviousPageControl(); // And now we'll unassign them (if they aren't assigned it causes a crash)
   //   vlfGuiCancelNextPageControl();
   //   vlfGuiSetPageControlEnable(0);

      if(mode == MENU_MAIN) {
         ResetScreen();
         vlfGuiCancelBottomDialog(); // has to be called here in handler function
         MainMenu(selitem); // selitem is last entered option
      }
   }

   SetWaitIcon(0);

   return VLF_EV_RET_NOTHING;
}

int OnMainMenuSelect(int select) {
   if( select < 5 && (umd_suspending || umd_resume_done != umd_resume_generation) )
      return VLF_EV_RET_NOTHING;

   selitem = select; // backup currently selected option
   
   SetWaitIcon(1);

   if( mode == MENU_MAIN ) {
      switch( select ) {
         case 0: // Dump
            if( STATUS_UMD && STATUS_MST ) { // allow only if UMD is read in and memorystick is present
               mode = MENU_DUMP;
               ResetScreen();
               DumpMenu(0);
            } 
            break;

         case 1: // Media Preview
            //if( flag_content == DONE  ) { // allow only if UMD is read in advanced && region matches
               mode = MENU_CONT;
               ResetScreen();
               //media_mode = 0;
               MEDIA(media_page, 0);
            //}
            break;
            
         case 2: // Primary Volume Descriptor
            if( flag_read_pvd == DONE ) { // allow only if UMD is read in advanced TODO
               mode = MENU_PVD;
               ResetScreen();
               PVD();
            } break;
      
         case 3: // Media Key Info
            if( flag_read_mki == DONE ) { // allow only if UMD is read in
               mode = MENU_MKI;
               ResetScreen();
               MKI(mki_page); // 0
            } break;
            
         case 4: // Physical Format Info
            if( flag_read_pfi == DONE ) { // allow only if UMD is read in
               mode = MENU_PFI;
               ResetScreen();
               PFI();
            } break;
            
         case 5: // DKI
            mode = MENU_DKI;
            ResetScreen();
            DKI();
            break;
            
         case 6: // Hardware Info
            mode = MENU_DI;
            ResetScreen();
            INFO();
            break;
            
         case 7: // Exit
            flag_exit = 1; // 
            sceKernelExitGame();
            break;
      } 
   } 
      
   SetWaitIcon(0);

   return VLF_EV_RET_NOTHING;
}

int OnErrorExit(int enter) {
   if (!enter)
      sceKernelExitGame();
   
   return VLF_EV_RET_NOTHING;
}

/*int OnTest(int enter) {
   if (enter) {
      ResetScreen();
      vlfGuiCancelBottomDialog();
      mode = MENU_DUMP;
      DumpMenu(selitem); // todo
      
      return VLF_EV_RET_REMOVE_HANDLERS;
   }
   
   if (!enter) {
      vlfGuiMessageDialog("Username is empty!", VLF_MD_TYPE_ERROR | VLF_MD_BUTTONS_NONE);
      return VLF_EV_RET_NOTHING;
   }

   return VLF_EV_RET_NOTHING;
}*/


/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////


void MainMenu(int select) {
   //SetTitle(NULL, "tex_bar_umd", "%s v%i.%02i", module_info.modname, module_info.modversion[1], module_info.modversion[0]); // custom UMD icon (only necessary here if sub-menus set other)
   
   if (mode == MENU_MAIN) {
      /// Central Menu
      char *items[] = { "Dump Options",         // MENU_DUMP   (when UMD is read in)
      
                        "Media Preview",        // MENU_CONT   (when UMD is read in advanced) // needs region match
                        "Volume Descriptor",    // MENU_PVD    (when UMD is read in advanced) // needs region match
                        "Media Key Index",      // MENU_MKI    (when UMD is read in)
                        "Physical Format Info", // MENU_PFI    (when UMD is read in)
                     
                        "Device Key Index",     // MENU_DKI     idstorage umd keys
                        "System Info",          // MENU_DI      "UMD Drive Info" UMD Firmware, Vendor etc

                        "Exit"
      }; 
      vlfGuiCentralMenu(sizeof(items) / sizeof(items[0]), items, select, OnMainMenuSelect, 480/4, 0); // 120 pixels to the right
      
      /// UMD Picture (Logo)
      if( DoesFileExist("resources/logo.png") )
         logo = vlfGuiAddPictureFile("resources/logo.png", 40, 30); // 40 from left, 30 from top (img is 200x200)
   
      
      #ifndef DEBUG
      /// Status
      vlf_text_status1 = vlfGuiAddText(40 + 100, 220, "");
      vlfGuiSetTextFontSize(vlf_text_status1, 0.68f);
      vlfGuiSetTextAlignment(vlf_text_status1, VLF_ALIGNMENT_CENTER);
      
      /// Status 2
      vlf_text_status2 = vlfGuiAddText(40 + 100, 238, ""); 
      vlfGuiSetTextFontSize(vlf_text_status2, 0.68f);
      vlfGuiSetTextAlignment(vlf_text_status2, VLF_ALIGNMENT_CENTER);
      #endif
            
      /// ID
      vlf_text_id = vlfGuiAddText(40 + 100, 80, "");
      vlfGuiSetTextFontSize(vlf_text_id, 0.60f);
      vlfGuiSetTextAlignment(vlf_text_id, VLF_ALIGNMENT_CENTER);
      
      /// Version
      vlf_text_ver = vlfGuiAddText(40 + 100, 175, "");
      vlfGuiSetTextFontSize(vlf_text_ver, 0.55f);
      vlfGuiSetTextAlignment(vlf_text_ver, VLF_ALIGNMENT_CENTER);
      
      /// Media
      vlf_text_media = vlfGuiAddText(40 + 50, 122, "");
      vlfGuiSetTextFontSize(vlf_text_media, 0.55f);
      vlfGuiSetTextAlignment(vlf_text_media, VLF_ALIGNMENT_CENTER);
      
      /// Region
      vlf_text_region = vlfGuiAddText(40 + 150, 122, "");
      vlfGuiSetTextFontSize(vlf_text_region, 0.55f);
      vlfGuiSetTextAlignment(vlf_text_region, VLF_ALIGNMENT_CENTER);
      
      /// Mounted volume
      //vlf_text_volume = vlfGuiAddText(208, 50, ""); // top right umd
      vlf_text_volume = vlfGuiAddText(40 + 100, 258, "");  // centered below (aka Status 3)
      vlfGuiSetTextFontSize(vlf_text_volume, 0.55f); // 0.68f
      vlfGuiSetTextAlignment(vlf_text_volume, VLF_ALIGNMENT_CENTER);
      
      
      #ifdef DEBUG
      str_status1 = vlfGuiAddText(40 + 100, 220, "debug1");
      vlfGuiSetTextFontSize(str_status1, 0.68f);
      vlfGuiSetTextAlignment(str_status1, VLF_ALIGNMENT_CENTER);
      str_status2 = vlfGuiAddText(40 + 100, 235, "debug2");
      vlfGuiSetTextFontSize(str_status2, 0.68f);
      vlfGuiSetTextAlignment(str_status2, VLF_ALIGNMENT_CENTER);
      str_status3 = vlfGuiAddText(40 + 100, 250, "debug3");
      vlfGuiSetTextFontSize(str_status3, 0.68f);
      vlfGuiSetTextAlignment(str_status3, VLF_ALIGNMENT_CENTER);
      #endif
      
      /// Bottom Dialog (do a custom one because menu more to the right and reset bug)
      button = vlfGuiAddPictureResource("system_plugin_fg.rco", vlfGuiGetButtonConfig() ? "tex_cross" : "tex_circle", 320 - 16, 252 + 2);
      vlf_texts[1] = vlfGuiAddText(320, 252, "Enter"); // 
      vlfGuiSetTextAlignment(vlf_texts[1], VLF_ALIGNMENT_LEFT);
      vlfGuiSetTextFontSize(vlf_texts[1], 0.70f);

   } else { // error - shouldn't be ever reached
      vlf_texts[1] = vlfGuiAddTextF(480/2, 272/2, "mode %d", mode); 
      vlfGuiSetTextAlignment(vlf_texts[1], VLF_ALIGNMENT_CENTER);
   }
   
   SetFade(); 
}
   
static void ClearUmdTexts(void) {
   if( vlf_text_id != NULL ) vlfGuiSetText(vlf_text_id, "");
   if( vlf_text_ver != NULL ) vlfGuiSetText(vlf_text_ver, "");
   if( vlf_text_media != NULL ) vlfGuiSetText(vlf_text_media, "");
   if( vlf_text_region != NULL ) vlfGuiSetText(vlf_text_region, "");
   if( vlf_text_volume != NULL ) vlfGuiSetText(vlf_text_volume, "");
}

static int IsUmdDriveReady(int status) {
   return status >= 0 && !(status & PSP_UMD_INITING) &&
          (status & (PSP_UMD_INITED | PSP_UMD_READY));
}

static int UmdReadyAfterResume(u64 *datasize) {
   static unsigned int seen_resume, displayed_resume;
   static u64 next_poll;
   unsigned int resume = umd_resume_generation;

   if( umd_suspending )
      return 0;

   if( umd_resume_done == resume ) {
      if( displayed_resume != resume ) {
         displayed_resume = resume;
         if( mode != MENU_DUMP_PROGRESS && !(mode == MENU_DUMP_USER_SWAP && k_full_stage == 2) ) {
            STATUS_UMD = 0;
            CONTENT = 0;
            flag_musicvideo = 0;
            *datasize = 0;
            u_id[0] = u_title[0] = u_version[0] = 0;

            if( mode == MENU_MAIN ) {
               if( umdicon != NULL )
                  umdicon = (VlfPicture)vlfGuiRemovePicture(umdicon);
            } else if( mode != MENU_DI && mode != MENU_DKI && mode != MENU_DUMP_SUCCESS ) {
               ResetScreen();
               vlfGuiCancelBottomDialog();
               mode = MENU_MAIN;
               MainMenu(0);
            }
         }
      }
      return 1;
   }

   u64 now = sceKernelGetSystemTimeWide();
   if( seen_resume != resume ) {
      seen_resume = resume;
      next_poll = now;
      ClearUmdTexts();
      if( vlf_text_status2 != NULL )
         vlfGuiSetText(vlf_text_status2, "");
   } else if( umd_resume_request != resume && now >= next_poll ) {
      next_poll = now + 100000;
      int present = sceUmdCheckMedium();
      if( present == 0 || (present > 0 && !umd_suspending && IsUmdDriveReady(sceUmdGetDriveStat())) )
         umd_resume_request = resume;
   }

   if( vlf_text_status1 != NULL )
      vlfGuiSetText(vlf_text_status1, "Waiting for UMD..");
   if( vlf_text_swapstatus != NULL )
      vlfGuiSetText(vlf_text_swapstatus, "Waiting for UMD..");
   return 0;
}

int app_main(int argc, char *argv[]) {
   int ret = -1;
   int umd_was_present = 0;
   u64 datasize = 0;
   
   /// firmware check
   int firmware = sceKernelDevkitVersion();
   if(firmware >= 0x06060000) { // 6.60 or higher because nids
      
      /// kxploit -> doesn't work in crt0 (before vlfinit call) so has to be here
      ret = pspXploitInitKernelExploit();
      if(ret == 0) {
         ret = pspXploitDoKernelExploit();
         if(ret == 0) {
            pspXploitExecuteKernel((u32)k_main); // kernel.c
            //pspXploitCloseP5(); // this missing before was responsible for suspend and vlfGuiMessageDialog not working because the savedialog was still open (now fixed https://github.com/pspdev/psp-cfw-sdk/commit/6c518824925627a30905b7129c543c58cd7c07be) 
         } // else return -1; // use ErrorExitScreen instead
      } // else return -1; // use ErrorExitScreen instead
   
   }
   
   
   /// vlf
   vlfGuiCacheResource("system_plugin");
   vlfGuiCacheResource("system_plugin_fg");
   
   vlfGuiSetModelSystem();
      
   vlfGuiSystemSetup(1, 1, 1);

   //vlfGuiSetBackgroundPlane(0xFF000000); // black as initial background color
    
   //SetTitle(NULL, "tex_bar_umd", "%s", module_info.modname); // without version
   SetTitle(NULL, "tex_bar_umd", "%s v%i.%02i", module_info.modname, module_info.modversion[1], module_info.modversion[0]); // custom UMD icon

   /*************** 24 x 24 ***************************************
     hexagon        "ps3scan_plugin.rco", "tex_infobar_icon"
     egg            "sysconf_plugin", "tex_bar_init_icon"
     usb            "sysconf_plugin", "tex_bar_usb_icon"
     questionmark   "video_plugin_videotoolbar.rco", "tex_help_bar_icon"
     folder         "dd_helper.rco", "tex_folder"
     update         "update_plugin.rco", "tex_update_icon"
     movie          "msvideo_main_plugin.rco", "title_icon"
     music          "music_browser_plugin.rco", "music_tex_bar_music"
     photo          "photo_player_plugin.rco", "tex_display_info_photo_icon"
     bluetooth      "impose_plugin.rco", "tex_bt_mark"    
     gamesharing    "netplay_plugin.rco", "tex_gameSharing_icon"
   *******************************************************/

   vlfGuiAddEventHandler(PSP_CTRL_SELECT, -1, OnChangeBackground, NULL);
   vlfGuiAddEventHandler(PSP_CTRL_START, -1, OnReset, NULL); // reset drive, spock, umdman etc


   /// pre-flight checks
   if( firmware < 0x06060000  ) // not 6.6x
      ErrorExitScreen("Unsupported Firmware!", 0);
   
   else if( ret != 0 ) // pspXploit* returned error 
      ErrorExitScreen("Kernel Exploit failed!", ret);
      
   else if( k_model == 4 || k_model == 5 ) // 05g/06g aka "PSP Go!"
      ErrorExitScreen("Unsupported Model!", 0);
      
   else if( k_tachyon == 0x00F00000 && k_baryon == 0  ) // PSPemu / Vita (pspXploit* fails first though so this won't be reached anyways)
      ErrorExitScreen("Unsupported Device!", 0);
   
   else if( k_umdpid[0] == 'D' ) // Test/Devkit in DVD mode (there is probably a better way to check)
      ErrorExitScreen("DVD mode is not supported!", 0);
      
   else  if( flag_init == ERROR ) // finding some crucial functions failed (pspXploitFindFunction)
      ErrorExitScreen("Couldn't find some crucial functions!", 0);
      
   else
      MainMenu(0);
   
   
   /// Main Loop
   while(1) {
      int umd_ready = UmdReadyAfterResume(&datasize);
      vlfGuiDrawFrame();
      if( !umd_ready || umd_suspending || umd_resume_done != umd_resume_generation )
         continue;

      ShowMetadataDumpResult();

      /// in-case memory stick was ejected. Reload pictures here (such a rare case though)
      if( mode == MENU_MAIN ) {
         if( logo == NULL && DoesFileExist("resources/logo.png") )
            logo = vlfGuiAddPictureFile("resources/logo.png", 40, 30); // 40 from left, 30 from top (img is 200x200)
      }
       
      sceUmdReplacePermit();
     
      /// UMD physically inserted (detect switch is pressed)
      if( sceUmdCheckMedium() ) {
         umd_was_present = 1;
         if( flag_reset == DONE )
            flag_reset = NOTRUN;
         
         ret = sceUmdGetDriveStat();
         //sprintf(textbuffer1, "0x%X ->", ret); 
         /*
         if( ret & 0x00 ) sprintf(textbuffer1, "%s INIT", textbuffer1);         //                     SCE_UMD_INIT          The UMD driver has been initiated.
         if( ret & 0x01 ) sprintf(textbuffer1, "%s NOT_PRESENT", textbuffer1);  //PSP_UMD_NOT_PRESENT  SCE_UMD_MEDIA_OUT     A medium has been removed.
         if( ret & 0x02 ) sprintf(textbuffer1, "%s PRESENT", textbuffer1);      //PSP_UMD_PRESENT      SCE_UMD_MEDIA_IN      A medium has been inserted.
         if( ret & 0x04 ) sprintf(textbuffer1, "%s CHANGED", textbuffer1);      //PSP_UMD_CHANGED      SCE_UMD_MEDIA_CHG     The inserted medium has changed.
         if( ret & 0x08 ) sprintf(textbuffer1, "%s INITING", textbuffer1);      //PSP_UMD_INITING      SCE_UMD_NOT_READY     The UMD device is not ready.
         if( ret & 0x10 ) sprintf(textbuffer1, "%s INITED", textbuffer1);       //PSP_UMD_INITED       SCE_UMD_READY         The UMD device is ready.
         if( ret & 0x20 ) sprintf(textbuffer1, "%s READY", textbuffer1);        //PSP_UMD_READY        SCE_UMD_READABLE      The inserted medium is readable.
         */
         if( sceUmdGetDriveStat() == 0x02 ) { // is PRESENT
            sprintf(textbuffer1, "Loading..");
            sprintf(swapbuffer, "Loading..");
            
            /// trigger Loading indicator
            if( waiticon == NULL ) // so that its loaded once
               SetWaitIcon(1);
         }
         
         if( (sceUmdGetDriveStat() & 0x08) || (sceUmdGetDriveStat() & 0x10) || (sceUmdGetDriveStat() & 0x20) ) { // is INITING or is INITED or is READY even (but never should be)
            sprintf(textbuffer1, "Reading Info..");
            sprintf(swapbuffer, "Reading Info..");
         
            /// GetDiscInfo
            if( flag_getinfo == NOTRUN ) {
               flag_getinfo = START;
			   
            } else if( flag_getinfo == ERROR ) { // we'll end up in here on OFW without umdman patch (restart after patch needed)
               sprintf(textbuffer1, "Error reading DiscInfo");
               sprintf(textbuffer2, "Re-insert UMD to try again!");
               sprintf(swapbuffer, "Error reading DiscInfo");
            
            } else if( flag_getinfo == DONE ) {
            
               if( mode == MENU_MAIN ) {
                  sprintf(textbuffer2, "Media 0x%X,  Region 0x%X", k_media, k_region); // here k_region is some combined value!
               
                  /// load icon on UMD depending
                  if( umdicon == NULL && DoesFileExist("resources/icon_game.png") ) {
                    if( k_media & 0x10 ) {
                      umdicon = vlfGuiAddPictureFile("resources/icon_game.png", 195, 178);
                    } else if( k_media & 0x20 ) {
                      if( flag_musicvideo == 1 ) // flag is set later though - not set immediately
                        umdicon = vlfGuiAddPictureFile("resources/icon_audio.png", 195, 178);
                      else umdicon = vlfGuiAddPictureFile("resources/icon_video.png", 195, 178);
                    } else if( k_media & 0x40 ) {
                      umdicon = vlfGuiAddPictureFile("resources/icon_audio.png", 195, 178);
                    }
                  }
               }
			   
            
               /// ReadMki
               if( flag_read_mki == NOTRUN ) {
                  //sprintf(textbuffer1, "Reading MKI..");
                  flag_read_mki = START;
               }
               if( flag_read_mki == ERROR ) { // can happen with VERY scratched UMD or Dummy 
                  sprintf(textbuffer1, "Error reading MKI");
                  sprintf(textbuffer2, "Re-insert UMD to try again!");
                  sprintf(swapbuffer, "Error reading MKI");
                  //sceKernelDelayThread(10000);
                  //flag_read_mki = START; // retry
               }
            
               /// ReadPfi
               if( flag_read_pfi == NOTRUN ) {
                  //sprintf(textbuffer1, "Reading PFI..");
                  flag_read_pfi = START;
               }
               if( flag_read_pfi == ERROR ) { // this can happen with bad timing and the UMD was read in before starting UMDTool
                  sprintf(textbuffer1, "Error reading PFI");
                  sprintf(textbuffer2, "Re-insert UMD to try again!");
                  sprintf(swapbuffer, "Error reading PFI");
                  //sceKernelDelayThread(10000);
                  //flag_read_pfi = START; // retry
                  flag_reset = START; // reset
               }
            
               /// Validate MKI <-> DKI
               if( flag_read_mki == DONE && flag_validate == NOTRUN ) {
                  //sprintf(textbuffer1, "Validating..");
                  flag_validate = START;
               }
            
               // // // // // // // // // // // // 
            
               if( flag_read_mki == DONE && flag_read_pfi == DONE ) { // when all are done (except PVD because wrong region discs or UMDT without PVD)               
                  STATUS_UMD = 1; // main flag ready for further operations (could be region locked still here)
               
                  if( flag_validate == DONE ) { // aka MKI match in DKI found
                    sprintf(textbuffer1, "Reading Media..");
                    sprintf(swapbuffer, "Reading Media..");
                 
                 
                    /// GetPVD 
                    if( flag_read_pvd == NOTRUN ) {
                      //sprintf(textbuffer1, "Reading PVD..");
                      flag_read_pvd = START;
                    }
                 
                 
                    if( STATUS_MST ) { // there is a memory stick inserted
                   
                      /// GetContent
                      if( flag_read_pvd == DONE && flag_content == NOTRUN  ) {
                        //sprintf(textbuffer1, "Preparing Content..");
                        flag_content = START;
                      }
                   
                      /// read SFO ID, Title, version
                      if( flag_content == DONE && flag_sfo == NOTRUN ) { // once
                        GenerateTarget(); // run once here, sets globals too
                     
                        if( k_media & 0x20 && flag_musicvideo == 1 && umdicon != NULL) // its actually a music video so use Music Icon
                           umdicon = (VlfPicture)vlfGuiRemovePicture(umdicon); // will be set in next loop
                        
                        flag_sfo = DONE;
                      }
                   
                    } else { // no memory stick - this is as far as we can go without
                      sprintf(textbuffer1, "'%s'", k_pvd_titleid);
                    }
                 
                 
                    // // // // // // // // // // // // 

                    if( flag_read_pvd == ERROR ) { // UMDT-99813 for example
                      sprintf(textbuffer1, "Error reading PVD");
                      sprintf(swapbuffer, "Error reading PVD");
                      //sprintf(textbuffer2, "%s", PrintHumanReadable(datasize)); // overwrites "Media, Region"
                    }
                    if( flag_read_pvd == DONE ) {
                         //sprintf(textbuffer1, "'%s'", k_pvd_titleid); // or SFO details "u_title", "u_version", "u_id"
                      //sprintf(textbuffer2, "%s", k_pvd_key);
                      if( datasize == 0 ) { // calc only once
                        datasize = (k_media_format_version ? (k_first_lba ? k_sectors_vol1 : k_sectors_vol0) : k_sectors ) * 0x800; // bytes     // (we do not use size from PVD here because of special cases like UMDT-99813)
                        if( *(int*)&k_pvd[0] == 0x30444301 && *(int*)&k_pvd[0x50] * 0x800 < datasize ) // actually use PVD size if available and smaller
                           datasize = *(int*)&k_pvd[0x50] * 0x800; 
                      }
                      sprintf(textbuffer2, "%s  –  %s", k_pvd_date, PrintHumanReadable(datasize)); // overwrites "Media, Region"
                    }
                 
                    if( flag_content == DONE && flag_sfo == DONE ) {
                      STATUS_UMD = 2; // ALL done!
                      sprintf(textbuffer1, "\"%s\"", u_title); 
                      if( strlen(textbuffer1) > 40 ) { // shorten if too long
                         strcpy(textbuffer1 + 36, "...\"\0");
                      }
                      sprintf(swapbuffer, "Waiting.."); // for swap disc page
                    }
      
                  } else if( flag_validate == ERROR ) {
                    sprintf(textbuffer1, "Unsupported region disc!"); // but region mismatch
                    sprintf(swapbuffer, "Unsupported region disc!"); // but region mismatch
                 
                  } else { // still working
                    sprintf(textbuffer1, "Validating..");
                    sprintf(swapbuffer, "Validating..");
                 
                  }
               }
            
               /************************************************************************************/
      
               /// Process - Switching mounted volumes
               if( mode == MENU_DUMP_SYSTEM_SWAP || mode == MENU_DUMP_USER_SWAP ) {
                  int user_volume = mode == MENU_DUMP_USER_SWAP;
                  if( k_media_format_version == 0 ) {
                     sprintf(swapbuffer, "Wrong UMD. Reinsert the original disc.");
                  } else if( flag_reset != START && flag_reset != INPROGRESS &&
                             flag_read_mki == DONE && flag_read_pfi == DONE ) {
                     if( !SwapDiscFingerprintMatches() ) {
                        sprintf(swapbuffer, "Wrong UMD. Reinsert the original disc.");
                     } else if( flag_validate == DONE &&
                                (flag_read_pvd == ERROR || (flag_read_pvd == DONE && flag_content == DONE)) ) {
                        CaptureDumpLogPvd();
                        CaptureDumpLogSfo();

                        int expected_lba = user_volume ? k_sectors_vol0 : 0;
                        if( STATUS_MST && k_first_lba == expected_lba ) {
                           int resume_full_dump = user_volume && k_full_stage == 2;
                           ClearScreen(resume_full_dump);
                           vlfGuiCancelBottomDialog();
                           if( resume_full_dump ) {
                              mode = MENU_DUMP_PROGRESS;
                              StartDumpStage();
                           } else {
                              mode = MENU_DUMP_SUMMARY;
                              DumpMenu_Check();
                           }
                        } else if( !STATUS_MST ) {
                           sprintf(swapbuffer, "No Memory Stick inserted.");
                        } else {
                           sprintf(swapbuffer, "Waiting for UMD..");
                        }
                     }
                  }
               }

               /// Process - refresh Summary Page(s) (in case user got there before SFO or even PVD was read in) aka STATUS_UMD != 2
               if( STATUS_UMD == 2 && (mode == MENU_DUMP_SUMMARY || mode == MENU_DUMP_MKI || mode == MENU_DUMP_PFI) ) {
                  if( summary_status == 1 ) { // TODO what if the user even started dumping already?!
                    ResetScreen();
                    vlfGuiCancelBottomDialog();
                    switch( mode ) {
						case MENU_DUMP_SUMMARY: DumpMenu_Check(); break;
						case MENU_DUMP_MKI: DumpMenu_Mki(0); break;
						case MENU_DUMP_PFI: DumpMenu_Pfi(0); break;
					}
                  }
               }         
                 
            
               /// Process - ContentView Updateing
               if( mode == MENU_CONT ) {
                  if(((media_page == 0 &&  GAME == TRUE) || (media_page == 1  && VIDEO == TRUE) || // content NOT loaded but GAME/VIDEO/AUDIO/UPDATE is true which means it has been dumped for the page
                    (media_page == 2 &&  AUDIO == TRUE) || (media_page == 3 && UPDATE == TRUE)) && CONTENT == 0 ) { 
                    ResetScreen();
                    vlfGuiCancelBottomDialog();
                    MEDIA(media_page, 0);
                  }
                  // reset is handled further below
               }
            
            
               /// Process - Dumping
               if( mode == MENU_DUMP_PROGRESS ) {
                  if( flag_dump_umd == START || flag_dump_umd == INPROGRESS ) {
                     UpdateDumpProgress();
                  } else if( flag_dump_umd == DISC_MISMATCH ) {
                     ClearScreen(1);
                     vlfGuiCancelBottomDialog();
                     SetDumpProgressBarHidden(1);
                     flag_dump_umd = NOTRUN;
                     mode = MENU_DUMP_USER_SWAP;
                     DumpMenu_Swap();
                     sprintf(swapbuffer, "Wrong UMD. Reinsert the original disc.");
                  } else if( flag_dump_umd == ERROR ) { 
                     ResetScreen();
                     vlfGuiCancelBottomDialog();
                     DumpFailed();
                     flag_dump_umd = NOTRUN;
                 
                  } else if( flag_dump_umd == DONE ) {
                     CaptureDumpLogSfo();
                     ClearScreen(k_full_stage == 2);
                     vlfGuiCancelBottomDialog();
                     flag_dump_umd = NOTRUN;
                     if( k_full_stage == 2 ) { // full-disc preservation, ask for the switch to the USER volume
                        SetDumpProgressBarHidden(1);
                        mode = MENU_DUMP_USER_SWAP;
                        flag_patch_spock9 = PATCH;
                        DumpMenu_Swap();
                     } else {
                        DumpSuccess();
                     }
                  }
               }
            }
            SetWaitIcon(0); // REMOVE Loading Icon
         }
		 
      
      /// no UMD physically inserted (detect switch is NOT pressed)   
      } else {
         sprintf(textbuffer1, "No UMD detected.");
         sprintf(textbuffer2, " ");
         
         //if( STATUS_UMD ) // only once
         //   previousumd = k_sectors; // backup for swap screen error detection
         
         if( umd_was_present && mode != MENU_DUMP_USER_SWAP && mode != MENU_DUMP_SYSTEM_SWAP )
            disc_removed = 1;
         else if( flag_reset == NOTRUN )
            flag_reset = START;
         umd_was_present = 0;
                     
            
         /// Process - exit menus
         if( STATUS_UMD && (mode == MENU_MKI || mode == MENU_PFI || mode == MENU_PVD || mode == MENU_DUMP || mode == MENU_DUMP_PRESERVATION_INFO || mode == MENU_DUMP_SUMMARY || /*mode == MENU_DUMP_FULL || mode == MENU_DUMP_SYSTEM || mode == MENU_DUMP_USER ||*/ mode == MENU_DUMP_SPOCK || mode == MENU_DUMP_MKI || mode == MENU_DUMP_PFI || mode == MENU_DUMP_RAW) ) { // go back to main menu when UMD taken out (or update values somehow? todo!)
            if( mode == MENU_DUMP || mode == MENU_DUMP_PRESERVATION_INFO || mode == MENU_DUMP_SUMMARY /*|| mode == MENU_DUMP_FULL || mode == MENU_DUMP_SYSTEM || mode == MENU_DUMP_USER*/ || mode == MENU_DUMP_SPOCK || mode == MENU_DUMP_MKI || mode == MENU_DUMP_PFI || mode == MENU_DUMP_RAW )
               selitem = 0; // because selitem is reused inside "Dump Options" menu 
            OnBackToMainMenu(0);
         }
         
         /// Process - Dumping in Progress
         if( STATUS_UMD && mode == MENU_DUMP_PROGRESS ) { // go to failed screen when UMD taken out while dumping
            ResetScreen();
            vlfGuiCancelBottomDialog();
            k_error = -45;
            DumpFailed();
         }
         
         /// Process - ContentView Reset
         if( mode == MENU_CONT ) {
            if(((media_page == 0 && GAME == FALSE) || (media_page == 1 && VIDEO == FALSE) || // content loaded but GAME/VIDEO/AUDIO/UPDATE is false which means disc has been changed
               (media_page == 2 && AUDIO == FALSE) || (media_page == 3 && UPDATE == FALSE)) && CONTENT == 1 ) { 
               ResetScreen();
               vlfGuiCancelBottomDialog();
               MEDIA(media_page, 0);
            }
         }
         
         if( STATUS_UMD ) {
            memset(u_id, 0, sizeof(u_id));
            memset(u_title, 0, sizeof(u_title));
            memset(u_version, 0, sizeof(u_version));
         
            memset(textbuffer2,0,sizeof(textbuffer2)); // clear details buffer
         }
         
         if( umdicon != NULL )
            umdicon = (VlfPicture)vlfGuiRemovePicture(umdicon);
         ClearUmdTexts();

         flag_musicvideo = 0; // reset
         datasize = 0; // reset
         STATUS_UMD = 0;

         SetWaitIcon(0); // REMOVE Loading Icon
      }
      
      /************************************************************************************/
      
      /// set/update main menu "on-UMD texts"
      if( STATUS_UMD == 1 || STATUS_UMD == 2 ) {
         if( vlf_text_volume != NULL ) { // as alternative to "logo_part.png"
            //vlfGuiSetText(vlf_text_volume, k_media_format_version ? ( k_first_lba ? "2nd" : "1st") : ""); // "2/2" : "1/2"
            vlfGuiSetText(vlf_text_volume, k_media_format_version ? ( k_first_lba ? "('USER' is mounted)" : "('SYSTEM' is mounted)") : "");
			//if(icon == NULL) icon = vlfGuiAddPictureResource("rss_browser_plugin.rco", ( k_first_lba ? "music_tex_codec_video" : "music_tex_codec_game"), 200, 50); // or show icon
         }
      }
      if( STATUS_UMD == 2 ) { // when fully read-in
         if( k_pvd_titleid[4] == '-' ) { // only if in XXXX-YYYYY format (some movies follow said format but most don't - those are usually too long)
            if( vlf_text_id != NULL )
               vlfGuiSetTextF(vlf_text_id, "%s", k_pvd_titleid);
         }
         if( u_version[0] != 0 )   { // only if there is a version 
            if( vlf_text_ver != NULL ) 
               vlfGuiSetTextF(vlf_text_ver, "v%s", u_version);
         }
         /* if( vlf_text_media != NULL ) {
            if( k_media & 0x10 || k_media & 0x20 || k_media & 0x40 ) { // if known.. 
               if( k_pvd_titleid[4] == '-' ) // AND a theres a title id - because otherwise it looks weird
                  vlfGuiSetTextF(vlf_text_media, "%s%s%s", k_media & 0x10 ? "G" : "", k_media & 0x20 ? "V" : "", k_media & 0x40 ? "A" : ""); // .. then "translate"
            } else vlfGuiSetTextF(vlf_text_media, "%X", k_media ); // if unknown then print value like 0x1000 or 0x4000 for TestDiscs
         } */
         /* if( vlf_text_region != NULL ) {
            vlfGuiSetTextF(vlf_text_region, "%X", k_region);
         } */
      }
      

      /// update selected option description text
      if( mode == MENU_DUMP && vlf_text_description != NULL) {
         char *dumpmenu[] = { "* Dump the 'USER' Volume data in ISO format", // Single-volume disc
                              "* Dump the 'SYSTEM' Volume data in ISO format", // Multi-volume disc
                              "* Dump the 'USER' Volume data in ISO format", // Multi-volume disc
                              "* Dump the whole disc including PFI, MKI and log automatically", // full-disc preservation
                              "* Dump the discs MediaKeyIndex to binary file", // MKI
                              "* Dump the discs PhysicalFormatInfo to binary file", // PFI
                              "* Display Spock related session information" }; // Spock 4/5
             
         int option = (k_media_format_version == 0 ? (vlfGuiCentralMenuSelection() == 0 ? 0 : vlfGuiCentralMenuSelection() + 2 ) // single
                                                   : vlfGuiCentralMenuSelection() + 1 ); // multi
         vlfGuiSetText(vlf_text_description, dumpmenu[option]);
         vlfGuiSetTextFontSize(vlf_text_description, TEXTSIZE_SMALL);
         vlfGuiSetTextAlignment(vlf_text_description, VLF_ALIGNMENT_CENTER);
     }


      /// MemoryStick check + message
      if( MScmIsMediumInserted() == 1 ) { // memory stick is inserted
         if( STATUS_MST == 0 ) // once (stick was just inserted)
            memset(textbuffer2,0,sizeof(textbuffer2));
         STATUS_MST = 1;
      } else { 
         if( STATUS_MST == 1 ) {// once (stick was just ejected)
            if( flag_dump_umd == START || flag_dump_umd == INPROGRESS ) // abort if memorystick ejected while dumping
               flag_dump_umd = ERROR; 
         }
         sprintf(textbuffer2, "No MemoryStick inserted."); 
         STATUS_MST = 0;
      }
   
      
      /// watermark
      #ifdef DEBUG
      if( vlf_text_watermark == NULL ) { 
         vlf_text_watermark = vlfGuiAddText(10, 25, "DEBUG"); // "DEBUG"
         //vlf_text_watermark = vlfGuiAddText(10, 25, "PREVIEW"); // "PREVIEW"
         vlfGuiSetTextFontSize(vlf_text_watermark, 0.50f);
         vlfGuiSetTextAlignment(vlf_text_watermark, VLF_ALIGNMENT_LEFT);
      }
      #endif
      
   
      /// set status message(s)
      #ifndef DEBUG
      if( vlf_text_status1 != NULL ) {
         utf8_to_utf16(textbuffer1, widebuffer);
         vlfGuiSetTextW(vlf_text_status1, widebuffer);
      }
      if( vlf_text_status2 != NULL ) {
         utf8_to_utf16(textbuffer2, widebuffer);
         vlfGuiSetTextW(vlf_text_status2, widebuffer);
      }
      #endif
      if( vlf_text_swapstatus != NULL )
         vlfGuiSetText(vlf_text_swapstatus, swapbuffer);
      
      
      /// TEST (just uncomment)
   /* if( vlf_text_teststatus == NULL ) { // initial
         vlf_text_teststatus = vlfGuiAddText(40 + 100, 30, "Test"); 
         vlfGuiSetTextFontSize(vlf_text_teststatus, TEXTSIZE_SMALL);
         vlfGuiSetTextAlignment(vlf_text_teststatus, VLF_ALIGNMENT_CENTER);
      } 
      if( vlf_text_teststatus != NULL ) { // update
         //vlfGuiSetTextF(vlf_text_teststatus, "mode %d, k_first_lba 0x%X", mode, k_first_lba);
         vlfGuiSetTextF(vlf_text_teststatus, "0x%08X", sceUmdGetDriveStat());
         //vlfGuiSetTextF(vlf_text_teststatus, "%d", background);
         //vlfGuiSetTextF(vlf_text_teststatus, "Error 0x%08X", k_error);
         //vlfGuiSetTextF(vlf_text_teststatus, "%s", k_umdpid);
         //vlfGuiSetTextF(vlf_text_teststatus, "%i 0x%08X", k_test, k_test);
         //vlfGuiSetTextF(vlf_text_teststatus, "0x%X 0x%X 0x%X 0x%X 0x%X 0x%X", k_DKI[0], k_DKI[1], k_DKI[2], k_DKI[3], k_DKI[4], k_DKI[5]);
     }
   */  
      
      /// debug strings
      #ifdef DEBUG
      if( str_status1 != NULL ) vlfGuiSetText(str_status1, debugbuffer1);
      if( str_status2 != NULL ) vlfGuiSetText(str_status2, debugbuffer2);
      if( str_status3 != NULL ) vlfGuiSetText(str_status3, debugbuffer3);
      #endif
      
      //vlfGuiSetTextW(str_status2, L"Test123™ どこでしょ レッ学校"); //test
      
   }
   return 0;
}
