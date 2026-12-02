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
#include <psppower.h>
#include <stdio.h>
#include <string.h>
#include <vlf.h>

#include "res/logo_png.h"
#include "res/tex_bar_umd_png.h"
#include "res/icon_game_png.h"
#include "res/icon_video_png.h"
#include "res/icon_audio_png.h"
#include "res/update_icon0_png.h"

extern int app_main(int argc, char *argv[]); // main.c


char app_path[256] = "test";
volatile int umd_suspending;
volatile unsigned int umd_resume_generation;

static int ExitCallback(int arg1, int arg2, void *common) {
   sceKernelExitGame();
   return 0;
}

static int PowerCallback(int arg1, int flags, void *common) {
   if( flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_RESUMING) )
      umd_suspending = 1;

   if( flags & PSP_POWER_CB_RESUME_COMPLETE ) {
      ++umd_resume_generation;
      umd_suspending = 0;
   }
   return 0;
}

static int CallbackThread(SceSize args, void *argp) {
   SceUID exit_callback = sceKernelCreateCallback("Exit Callback", ExitCallback, NULL);
   if( exit_callback >= 0 )
      sceKernelRegisterExitCallback(exit_callback);

   SceUID power_callback = sceKernelCreateCallback("Power Callback", PowerCallback, NULL);
   if( power_callback >= 0 && scePowerRegisterCallback(-1, power_callback) < 0 )
      sceKernelDeleteCallback(power_callback);

   sceKernelSleepThreadCB();
   return 0;
}

int SetupCallbacks(void) {
   int thid = sceKernelCreateThread("update_thread", CallbackThread, 0x11, 0xFA0, 0, 0);
   if(thid >= 0)
      sceKernelStartThread(thid, 0, 0);

   return thid;
}

void ExtractResource(char *path, char *buf, int size) {
   SceUID out, test;
   
   test = sceIoOpen(path, PSP_O_RDONLY, 0777);
   if( test >= 0 ) 
      sceIoClose(test); 
   
   else { // file does not exist
      out = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT, 0777);
      sceIoWrite(out, buf, size);
      sceIoClose(out);
   }
}

int start_thread(SceSize args, void *argp) {
   SetupCallbacks();

   char *path = (char *)argp;
   int last_trail = -1;
   int i;

   if (path) {
      for (i = 0; path[i]; i++) {
         app_path[i] = path[i]; // backup for later
         if (path[i] == '/')
            last_trail = i;
      }
   }

   if (last_trail >= 0) {
      path[last_trail] = 0;
      app_path[last_trail] = 0;
   }
   
   sceIoChdir(path);
   path[last_trail] = '/'; // repair

   
   sceIoMkdir("resources", 0777); // if not there yet
   
   ExtractResource("resources/logo.png", (void *)logo_png, logo_png_size);
   ExtractResource("resources/tex_bar_umd.png", (void *)tex_bar_umd_png, tex_bar_umd_png_size);
   
   ExtractResource("resources/icon_game.png", (void *)icon_game_png, icon_game_png_size);
   ExtractResource("resources/icon_video.png", (void *)icon_video_png, icon_video_png_size);
   ExtractResource("resources/icon_audio.png", (void *)icon_audio_png, icon_audio_png_size);
   
   ExtractResource("resources/UPDATE_ICON0.PNG", (void *)UPDATE_ICON0_PNG, UPDATE_ICON0_PNG_size);
   
   vlfGuiInit(15000, app_main);
   
   return sceKernelExitDeleteThread(0);
}

