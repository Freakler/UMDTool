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

enum { // for flags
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

enum {
   MENU_MAIN,
   MENU_DUMP,
   MENU_DUMP_CHECK,
   MENU_DUMP_SYSTEM_SWAP,
   MENU_DUMP_USER_SWAP, // 4
   MENU_DUMP_MKI,
   MENU_DUMP_PFI,
   MENU_DUMP_SPOCK,
   MENU_DUMP_RAW,
   MENU_DUMP_SUMMARY, // 9
   MENU_DUMP_PROGRESS,
   MENU_CONT,
   MENU_PVD,
   MENU_MKI,
   MENU_DKI,
   MENU_PFI,
   MENU_DI,
   MENU_USB,
   MENU_DUMP_PRESERVATION_INFO,
   MENU_DUMP_SUCCESS
};

#define SwapEndian32(data)   \
( (((data) >> 24) & 0x000000FF) | (((data) >>  8) & 0x0000FF00) | \
  (((data) <<  8) & 0x00FF0000) | (((data) << 24) & 0xFF000000) ) 
  
#define SwapEndian16(data)   \
( (((data) >> 8) & 0x00FF) | (((data) << 8) & 0xFF00) ) 
  
typedef struct  __attribute__((packed)) {
   u32 signature;
   u32 version;
   u32 fields_table_offs;
   u32 values_table_offs;
   int nitems;
} SFOHeader;

typedef struct __attribute__((packed)) {
   u16 field_offs;
   u8  unk;
   u8  type; // 0x2 -> string, 0x4 -> number
   u32 unk2;
   u32 unk3;
   u16 val_offs;
   u16 unk4;
} SFODir;

 
int OnBackToMainMenu(int enter);
int OnErrorExit(int);

int OnCheck(int enter);
int OnBackToDumpMenu(int enter);
int OnDumpMenuSelect(int select);

int OnMediaNext(void *param);
int OnMediaPrev(void *param);

int OnMkiChangePage(void *param);

void ResetScreen();
void DumpMenu_Summary();
void DumpMenu(int);
void MainMenu(int);

void DumpInProgress();
void DumpSuccess();
void DumpAborted();
void DumpFailed();

int OnDumpInProgress(int enter);
int OnDumpSuccess(int enter);
int OnDumpAborted(int enter);
int OnDumpFailed(int enter);

void PrepareDumpLog(const char *elapsed_time, int timestamp_result);
int OnSaveDumpLog(void *param);

int OnMediaShowMore(void *param);

#define TEXTSIZE_SMALL 0.65f

#define vlf_text_items 48
VlfText vlf_texts[vlf_text_items];

VlfText titletext = NULL;
VlfPicture titlepicture = NULL;

VlfPicture logo = NULL;
VlfPicture umdicon = NULL;
VlfPicture icon = NULL;
VlfPicture icon0 = NULL;
VlfPicture button = NULL;
VlfText str_status1 = NULL;
VlfText str_status2 = NULL;
VlfText str_status3 = NULL;

VlfText vlf_text_usb = NULL; 
VlfText vlf_text_swapstatus = NULL; 
VlfText vlf_text_teststatus = NULL; 
VlfText vlf_text_status1 = NULL; 
VlfText vlf_text_status2 = NULL; 
VlfText vlf_text_id = NULL; 
VlfText vlf_text_ver = NULL; 
VlfText vlf_text_media = NULL; 
VlfText vlf_text_region = NULL;
VlfText vlf_text_volume = NULL;
VlfText vlf_text_watermark = NULL;
VlfText vlf_text_description = NULL;

VlfText vlf_progresstext = NULL;
VlfText vlf_progresspercent = NULL;

VlfText save_log_status;

VlfProgressBar vlf_progressbar = NULL;
VlfShadowedPicture left = NULL;
VlfShadowedPicture right = NULL;
VlfShadowedPicture waiticon = NULL;
