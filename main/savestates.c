/**
 * Mupen64 - savestates.c
 * Copyright (C) 2002 Hacktarux
 *
 * Mupen64 homepage: http://mupen64.emulation64.com
 * email address: hacktarux@yahoo.fr
 * 
 * If you want to contribute to the project please contact
 * me first (maybe someone is already making what you are
 * planning to do).
 *
 *
 * This program is free software; you can redistribute it and/
 * or modify it under the terms of the GNU General Public Li-
 * cence as published by the Free Software Foundation; either
 * version 2 of the Licence, or any later version.
 *
 * This program is distributed in the hope that it will be use-
 * ful, but WITHOUT ANY WARRANTY; without even the implied war-
 * ranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public Licence for more details.
 *
 * You should have received a copy of the GNU General Public
 * Licence along with this program; if not, write to the Free
 * Software Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139,
 * USA.
 *
**/

#include <zlib.h>
#include <lz4frame.h>
#include <stdlib.h>
#include <string.h>

#include "vcr.h"

#include "savestates.h"
#include "guifuncs.h"
#include "rom.h"
#include "../memory/memory.h"
#include "../memory/flashram.h"
#include "../r4300/r4300.h"
#include "../r4300/interupt.h"

#include "../lua/LuaConsole.h"

extern unsigned long interp_addr;
extern int *autoinc_save_slot;

int savestates_job = 0;
int savestates_job_success = 1;
bool savestates_ignore_nonmovie_warnings = false;

bool old_st; //.st that comes from no delay fix mupen, it has some differences compared to new st:
			 //- one frame of input is "embedded", that is the pif ram holds already fetched controller info.
			 //- execution continues at exception handler (after input poll) at 0x80000180.
bool lockNoStWarn;

static unsigned int slot = 0;
static char fname[MAX_PATH] = {0,};

static void savestates_load_gzip(char* filename, char* buf, bool silence_not_found_error);
static void savestates_load_lz4(char* filename, char* buf, bool silence_not_found_error);

void savestates_select_slot(unsigned int s)
{
	if (s > 9) 
		return;
	slot = s;
}

void savestates_select_filename(const char *fn)
{
	//don't remove, this could happen when saving st with lua probably
	if (strlen((const char *)fn) >= MAX_PATH)
		return;
	slot += 10;
	strcpy(fname, (const char *)fn);
}

unsigned const char * savestates_get_selected_filename()
{
	return (unsigned const char *) fname;
}

void savestates_save()
{
	char *filename, buf[1024];
	gzFile f;
	int len, i, filename_f = 0;
   
	savestates_job_success = TRUE;
   
	if (*autoinc_save_slot)
	{
		if (++slot == 10)
		{
			slot = 0;
		}
	}
   
	if (slot <= 9)
	{
		filename = (char*)malloc(strlen(get_savespath())+
		strlen(ROM_SETTINGS.goodname)+4+1);
		strcpy(filename, get_savespath());
		strcat(filename, ROM_SETTINGS.goodname);
		strcat(filename, ".st");
		sprintf(buf, "%d", slot);
		strcat(filename, buf);
	}
	else
	{
		filename = (char*)malloc(strlen(fname)+1);
		strcpy(filename, fname);
		slot -= 10;
		filename_f = 1;
	}

	{
		char str [512];
		if(filename_f)
			sprintf(str, "saving %-200s", filename);
		else
			sprintf(str, "saving slot %d", slot);
		display_status(str);
	}
   	
	f = gzopen(filename, "wb");
	free(filename);
   
	gzwrite(f, ROM_SETTINGS.MD5, 32);
   
	gzwrite(f, &rdram_register, sizeof(RDRAM_register));
	gzwrite(f, &MI_register, sizeof(mips_register));
	gzwrite(f, &pi_register, sizeof(PI_register));
	gzwrite(f, &sp_register, sizeof(SP_register));
	gzwrite(f, &rsp_register, sizeof(RSP_register));
	gzwrite(f, &si_register, sizeof(SI_register));
	gzwrite(f, &vi_register, sizeof(VI_register));
	gzwrite(f, &ri_register, sizeof(RI_register));
	gzwrite(f, &ai_register, sizeof(AI_register));
	gzwrite(f, &dpc_register, sizeof(DPC_register));
	gzwrite(f, &dps_register, sizeof(DPS_register));
	gzwrite(f, rdram, 0x800000);
	gzwrite(f, SP_DMEM, 0x1000);
	gzwrite(f, SP_IMEM, 0x1000);
	gzwrite(f, PIF_RAM, 0x40);

	save_flashram_infos(buf);
	gzwrite(f, buf, 24);
   
	gzwrite(f, tlb_LUT_r, 0x100000);
	gzwrite(f, tlb_LUT_w, 0x100000);
   
	gzwrite(f, &llbit, 4);
	gzwrite(f, reg, 32*8);
	for (i=0; i<32; i++)
		gzwrite(f, reg_cop0+i, 8); // *8 for compatibility with old versions purpose
	gzwrite(f, &lo, 8);
	gzwrite(f, &hi, 8);
	gzwrite(f, reg_cop1_fgr_64, 32*8);
	gzwrite(f, &FCR0, 4);
	gzwrite(f, &FCR31, 4);
	gzwrite(f, tlb_e, 32*sizeof(tlb));
	if (!dynacore && interpcore) 
		gzwrite(f, &interp_addr, 4);
	else 
		gzwrite(f, &PC->addr, 4);
   
	gzwrite(f, &next_interupt, 4);
	gzwrite(f, &next_vi, 4);
	gzwrite(f, &vi_field, 4);
   
	len = save_eventqueue_infos(buf);
	gzwrite(f, buf, len);

	// re-recording
	BOOL movieActive = VCR_isActive();
	gzwrite(f, &movieActive, sizeof(movieActive));
	if(movieActive)
	{
		char* movie_freeze_buf = NULL;
		unsigned long movie_freeze_size = 0;

		VCR_movieFreeze(&movie_freeze_buf, &movie_freeze_size);
		if(movie_freeze_buf)
		{
			gzwrite(f, &movie_freeze_size, sizeof(movie_freeze_size));
			gzwrite(f, movie_freeze_buf, movie_freeze_size);
			free(movie_freeze_buf);
		}
		else
		{
			fprintf(stderr, "Failed to save movie snapshot.\n");
			savestates_job_success = FALSE;
		}
	}
	AtSaveStateLuaCallback();
	// /re-recording

	if (gzclose(f) != Z_OK)
	{
		savestates_job_success = FALSE;
		warn_savestate("Savestate error", "Failed to write savestate");
	}
}

void savestates_load(bool silenceNotFoundError)
{
#define BUFLEN 1024
	char *filename, buf[BUFLEN];

	savestates_job_success = TRUE;
   
	//construct .st name for 1-9 slots based on rom name and number
	if (slot <= 9)
	{
		filename = (char*)malloc(strlen(get_savespath())+
		strlen(ROM_SETTINGS.goodname)+4+1);
		strcpy(filename, get_savespath());
		strcat(filename, ROM_SETTINGS.goodname);
		strcat(filename, ".st");
		sprintf(buf, "%d", slot);
		strcat(filename, buf);
	}
	//tricky method, slot is greater than 9, so it uses a global fname array, imo bad programming there but whatever
	else
	{
		filename = (char*)malloc(strlen(fname)+11);
		strcpy(filename, fname);
		//slot -= 10;
	}
	char str[512];

	//print info about loading slot to console,
	if (slot > 9)
	{
		char base[MAX_PATH];
		_splitpath(filename, 0, 0, base, 0);
		sprintf(str, "Loading %s.st", base);
	}
	else{
		sprintf(str, "Loading slot %d", slot);
		sprintf(fname, "Slot %d", slot);
	}

	DWORD file_att = GetFileAttributesA((LPCSTR)filename);
#define FILE_INVALID(file_attributes) ((file_attributes) == INVALID_FILE_ATTRIBUTES || ((file_attributes) & FILE_ATTRIBUTE_DIRECTORY))

	//try loading .savestate, workaround for discord...
	if (slot > 9 && FILE_INVALID(file_att) && strlen(filename) >= 3)
	{
		filename[strlen(filename) - 3] = '\0';
		strcat(filename, ".savestate");
		file_att = GetFileAttributesA((LPCSTR)filename);
	}

    //failed opening st
	if (FILE_INVALID(file_att))
	{
		if (silenceNotFoundError) {
			printf("Silent st fail: Savestate \"%s\" not found.\n", filename);
			savestates_job_success = FALSE;
			free(filename);
			return;
		}
		if (slot > 9)
		{
			//print .st not .savestate because
			filename[strlen(filename) - 10] = '\0';
			strcat(filename, ".st");
		}
		printf("Savestate \"%s\" not found.\n", filename); //full path for debug
		free(filename);
		warn_savestate(0, "Savestate not found"); // example: removing this (also happens sometimes normally) will make "loading slot" text flicker for like a milisecond which looks awful,
												  // by moving the warn function it doesn't do this anymore 
		savestates_job_success = FALSE;
		return;
	}
	display_status(str);

	char file_signature[4] = { 0 };
	HANDLE file = CreateFileA(filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (file == INVALID_HANDLE_VALUE)
	{
		if (!silenceNotFoundError)
			warn_savestate("Savestate error", "Savestate file not found");
		goto cleanup;
	}
	// file_att used as discard here. win32 expects that parameter to not be null.
	if (!ReadFile(file, file_signature, sizeof(file_signature), &file_att, NULL))
	{
		goto cleanup;
	}
	LARGE_INTEGER file_size;
	if (!GetFileSizeEx(file, &file_size))
	{
		goto cleanup;
	}
	CloseHandle(file);

	if (!_memicmp(file_signature, "\x1F\x8B", 2))
	{
		savestates_load_gzip(filename, buf, silenceNotFoundError);
	}
	else if (!_memicmp(file_signature, "\x04\x22\x4D\x18", sizeof(file_signature)))
	{
		savestates_load_lz4(filename, buf, silenceNotFoundError);
	}
	else
	{
		warn_savestate("Savestate error", "Savestate failed to decompress.");
		goto cleanup;
	}

	free(filename);

	extern bool ignore,old_st;
	//legacy .st fix, makes BEQ instruction ignore jump, because .st writes new address explictly.
	//This should cause issues anyway but libultra seems to be flexible (this means there's a chance it fails).
	//For safety, load .sts in dynarec because it completely avoids this issue by being differently coded
	old_st = (interp_addr == 0x80000180 || PC->addr == 0x80000180);
	//doubled because can't just reuse this variable
	if (interp_addr == 0x80000180 || (PC->addr == 0x80000180 && !dynacore))
		ignore = true;
	if (!dynacore && interpcore)
	{
		//printf(".st jump: %x, stopped here:%x\n", interp_addr, last_addr);
		last_addr = interp_addr;
	}
	else
	{
		//printf(".st jump: %x, stopped here:%x\n", PC->addr, last_addr);
		last_addr = PC->addr;
	}

	return;

cleanup:
	if (filename) free(filename);
	if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
	savestates_job_success = FALSE;
}

static void savestates_load_gzip(char* filename, char* buf, bool silence_not_found_error)
{
	int len, i;

	//printf("--------st start---------\n");
	gzFile f = gzopen(filename, "rb");
	if (!f)
	{
		savestates_job_success = FALSE;
		return;
	}

	gzread(f, buf, 32);
	if (memcmp(buf, ROM_SETTINGS.MD5, 32))
	{
		if (!VCR_isRecording())
			warn_savestate("Savestate hash mismatch", "Savestate header doesn't match ROM MD5 hash. Possible region mismatch or corrupted file.");
		else
			warn_savestate("Savestate hash mismatch", "Savestate header doesn't match ROM MD5 hash. Possible region mismatch or corrupted file.\n"
						   "Recording will be stopped!", TRUE);

		gzclose(f);
		savestates_job_success = FALSE;
		if (VCR_isRecording()) VCR_stopRecord(1);
		else VCR_stopPlayback();
		return;
	}

	gzread(f, &rdram_register, sizeof(RDRAM_register));
	gzread(f, &MI_register, sizeof(mips_register));
	gzread(f, &pi_register, sizeof(PI_register));
	gzread(f, &sp_register, sizeof(SP_register));
	gzread(f, &rsp_register, sizeof(RSP_register));
	gzread(f, &si_register, sizeof(SI_register));
	gzread(f, &vi_register, sizeof(VI_register));
	gzread(f, &ri_register, sizeof(RI_register));
	gzread(f, &ai_register, sizeof(AI_register));
	gzread(f, &dpc_register, sizeof(DPC_register));
	gzread(f, &dps_register, sizeof(DPS_register));
	gzread(f, rdram, 0x800000);
	gzread(f, SP_DMEM, 0x1000);
	gzread(f, SP_IMEM, 0x1000);
	gzread(f, PIF_RAM, 0x40);

	gzread(f, buf, 24);
	load_flashram_infos(buf);

	gzread(f, tlb_LUT_r, 0x100000);
	gzread(f, tlb_LUT_w, 0x100000);

	gzread(f, &llbit, 4);
	gzread(f, reg, 32 * 8);
	for (i = 0; i < 32; i++)
	{
		gzread(f, reg_cop0 + i, 4);
		gzread(f, buf, 4); // for compatibility with old versions purpose
	}
	gzread(f, &lo, 8);
	gzread(f, &hi, 8);
	gzread(f, reg_cop1_fgr_64, 32 * 8);
	gzread(f, &FCR0, 4);
	gzread(f, &FCR31, 4);
	gzread(f, tlb_e, 32 * sizeof(tlb));
	if (!dynacore && interpcore)
		gzread(f, &interp_addr, 4);
	else
	{
		int i;
		gzread(f, &len, 4);
		for (i = 0; i < 0x100000; i++)
			invalid_code[i] = 1;
		jump_to(len);
	}

	gzread(f, &next_interupt, 4);
	gzread(f, &next_vi, 4);
	gzread(f, &vi_field, 4);

	for (len = 0; len < BUFLEN; len += 8)
	{
		gzread(f, buf + len, 4);
		if (*((unsigned long*)&buf[len]) == 0xFFFFFFFF)
			break;
		gzread(f, buf + len + 4, 4);
	}
	if (len == BUFLEN)
	{ // Exhausted the buffer and still no terminator. Prevents the buffer overflow "Queuecrush".
		fprintf(stderr, "Snapshot event queue terminator not reached.\n");
		savestates_job_success = FALSE;
		warn_savestate("Savestate error", "Event queue too long (Savestate corrupted?)");
		gzclose(f);
		return;
	}
	load_eventqueue_infos(buf);

	BOOL movieSnapshot;
	gzread(f, &movieSnapshot, sizeof(movieSnapshot));
	if (VCR_isActive() && !movieSnapshot)
	{
		fprintf(stderr, "Can't load a non-movie snapshot while a movie is active.\n");
		savestates_job_success = FALSE;
		//goto failedLoad;
	}

	if (movieSnapshot) // even if a movie isn't active we still want to parse through this in case other stuff is added later on in the save format
	{
		unsigned long movieInputDataSize = 0;
		gzread(f, &movieInputDataSize, sizeof(movieInputDataSize));
		char* local_movie_data = (char*)malloc(movieInputDataSize * sizeof(char));
		int readBytes = local_movie_data ? gzread(f, local_movie_data, movieInputDataSize) : -1;
		if (!local_movie_data || readBytes != movieInputDataSize)
		{
			fprintf(stderr, "Corrupt movie snapshot.\n");
			if (local_movie_data)
				free(local_movie_data);
			savestates_job_success = FALSE;
			goto failedLoad;
		}
		int code = VCR_movieUnfreeze(local_movie_data, movieInputDataSize);
		if (local_movie_data)
			free(local_movie_data);
		if (code != SUCCESS && !VCR_isIdle())
		{
			bool stop = false;
			char errStr[1024];
			strcpy(errStr, "Failed to load movie snapshot,\n");
			switch (code)
			{
			case NOT_FROM_THIS_MOVIE:
				strcat(errStr, "snapshot not from this movie\n");
				break;
			case NOT_FROM_A_MOVIE:
				strcat(errStr, "not a movie snapshot\n");
				break;// shouldn't get here...
			case INVALID_FRAME:
				strcat(errStr, "invalid frame number\n");
				break;
			case WRONG_FORMAT:
				strcat(errStr, "wrong format\n");
				stop = true;
				break;
			}
			if (savestates_ignore_nonmovie_warnings)
			{
				display_status("Warning: mismatched savestate\n");
			}
			else
			{
				printWarning(errStr);
				if (stop && VCR_isRecording()) VCR_stopRecord(1);
				else if (stop) VCR_stopPlayback();
				savestates_job_success = FALSE;
				goto failedLoad;
			}
		}
	}
	else // loading a non-movie snapshot from a movie
	{
		if (VCR_isActive() && savestates_ignore_nonmovie_warnings)
		{
			display_status("Warning: non-movie savestate\n");
		}
		else if (VCR_isActive() && !silence_not_found_error && !lockNoStWarn)
		{
			if (MessageBox(NULL, "This savestate isn't from this movie, do you want to load it? (will desync your movie)", "Warning", MB_YESNO | MB_ICONWARNING) == 7)
			{
				printf("[VCR]: Warning: The movie has been stopped to load this non-movie snapshot.\n");
				if (VCR_isPlaying())
					VCR_stopPlayback();
				else
					VCR_stopRecord(1);
			}
			lockNoStWarn = false; //reset
		}
	}
	AtLoadStateLuaCallback();
	//extern long m_currentSample;
	//printf(".st frame: %d\n", m_currentSample);
	//printf("--------st end-----------\n");
failedLoad:

	gzclose(f);

}

static void savestates_load_lz4(char* filename, char* buf, bool silence_not_found_error)
{
#define LZ4_READ_CHUNK 64 * 1024 // 64 KB
#define LZ4_INITIAL_LIM 11 * 1024 * 1024 // 11 MB
#define LZ4_GROW_STEP 1 * 1024 * 1024 // 1 MB
#define LZ4_GROW_LIM 64 * 1024 * 1024 // 64 MB
	int i, len;
	char* data = NULL;
	char* src_buf = NULL;
	HANDLE file = INVALID_HANDLE_VALUE;
	LZ4F_dctx* lz4_ctx = NULL;

	size_t data_cap = 12u * 1024u * 1024u;
	size_t data_pos = 0;

	data = (char*)malloc(data_cap);
	if (!data) goto cleanup;

	src_buf = (char*)malloc(LZ4_READ_CHUNK);
	if (!src_buf) goto cleanup;

	file = CreateFileA(filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (file == INVALID_HANDLE_VALUE) { if (!silence_not_found_error) warn_savestate("Savestate error", "Savestate file not found"); goto cleanup; }

	LZ4F_errorCode_t err = LZ4F_createDecompressionContext(&lz4_ctx, LZ4F_VERSION);
	if (LZ4F_isError(err)) goto cleanup;

	size_t next_hint = 1;

	while (next_hint != 0)
	{
		DWORD bytes_read = 0;
		if (!ReadFile(file, src_buf, LZ4_READ_CHUNK, &bytes_read, NULL)) goto cleanup;
		if (bytes_read == 0) break;

		size_t src_pos = 0;
		while (src_pos < (size_t)bytes_read && next_hint != 0)
		{
			// 11MB is already a good enough buffer since savestates are like 10.5MB, but ai hallucinated some
			// bullshit about modern mupen storing screenshots in savestates, which even tho false sounds like 
			// the kind of BS auru would implement lmfao
			// EDIT: what the fuck
			if (data_cap - data_pos < LZ4_GROW_STEP)
			{
				size_t new_cap = data_cap + LZ4_GROW_STEP;
				if (new_cap > LZ4_GROW_LIM) goto cleanup;
				char* grown = (char*)realloc(data, new_cap);
				if (!grown) goto cleanup;
				data = grown;
				data_cap = new_cap;
			}

			size_t src_chunk = (size_t)bytes_read - src_pos;
			size_t dst_chunk = data_cap - data_pos;

			next_hint = LZ4F_decompress(
				lz4_ctx,
				data + data_pos, &dst_chunk,
				src_buf + src_pos, &src_chunk,
				NULL
			);

			if (LZ4F_isError(next_hint)) { warn_savestate("Savestate error", "Savestate is corrupted or not in proper LZ4 format"); goto cleanup; }

			src_pos += src_chunk;
			data_pos += dst_chunk;
		}
	}
	// truncated file check
	if (next_hint != 0)
	{
		warn_savestate("Savestate error", "Savestate file ended unexpectadely. Likely corrupted.");
		goto cleanup;
	}

	LZ4F_freeDecompressionContext(lz4_ctx);
	CloseHandle(file);
	free(src_buf);
	lz4_ctx = NULL;
	file = INVALID_HANDLE_VALUE;
	src_buf = NULL;
	
	// lmaooooo gemini said it couldn't create a macro to replicate fread() with a memory buffer and i was like "bitch clanker check this shit"
#define mem_read_position_var data_pos
#define mem_read(buffer, dst, size) do { \
	if ((size) > data_size - mem_read_position_var) goto cleanup; \
	memcpy((dst), &(buffer)[mem_read_position_var], (size)); \
	mem_read_position_var += (size); \
} while (0);

	size_t data_size = data_pos;
	data_pos = 0;
	mem_read(data, buf, 32);
	if (memcmp(buf, ROM_SETTINGS.MD5, 32))
	{
		if (!VCR_isRecording())
			warn_savestate("Savestate hash mismatch", "Savestate header doesn't match ROM MD5 hash. Possible region mismatch or corrupted file.");
		else
			warn_savestate("Savestate hash mismatch", "Savestate header doesn't match ROM MD5 hash. Possible region mismatch or corrupted file.\n"
						   "Recording will be stopped!", TRUE);

		if (VCR_isRecording()) VCR_stopRecord(1);
		else VCR_stopPlayback();
		goto cleanup;
	}

	mem_read(data, &rdram_register, sizeof(RDRAM_register));
	mem_read(data, &MI_register, sizeof(mips_register));
	mem_read(data, &pi_register, sizeof(PI_register));
	mem_read(data, &sp_register, sizeof(SP_register));
	mem_read(data, &rsp_register, sizeof(RSP_register));
	mem_read(data, &si_register, sizeof(SI_register));
	mem_read(data, &vi_register, sizeof(VI_register));
	mem_read(data, &ri_register, sizeof(RI_register));
	mem_read(data, &ai_register, sizeof(AI_register));
	mem_read(data, &dpc_register, sizeof(DPC_register));
	mem_read(data, &dps_register, sizeof(DPS_register));
	mem_read(data, rdram, 0x800000);
	mem_read(data, SP_DMEM, 0x1000);
	mem_read(data, SP_IMEM, 0x1000);
	mem_read(data, PIF_RAM, 0x40);

	mem_read(data, buf, 24);
	load_flashram_infos(buf);

	mem_read(data, tlb_LUT_r, 0x100000);
	mem_read(data, tlb_LUT_w, 0x100000);

	mem_read(data, &llbit, 4);
	mem_read(data, reg, 32 * 8);
	for (i = 0; i < 32; i++)
	{
		mem_read(data, reg_cop0 + i, 4);
		mem_read(data, buf, 4); // for compatibility with old versions purpose
	}
	mem_read(data, &lo, 8);
	mem_read(data, &hi, 8);
	mem_read(data, reg_cop1_fgr_64, 32 * 8);
	mem_read(data, &FCR0, 4);
	mem_read(data, &FCR31, 4);
	mem_read(data, tlb_e, 32 * sizeof(tlb));
	if (!dynacore && interpcore)
	{
		mem_read(data, &interp_addr, 4);
	}
	else
	{
		int i;
		mem_read(data, &len, 4);
		for (i = 0; i < 0x100000; i++)
			invalid_code[i] = 1;
		jump_to(len);
	}

	mem_read(data, &next_interupt, 4);
	mem_read(data, &next_vi, 4);
	mem_read(data, &vi_field, 4);

	for (len = 0; len < BUFLEN; len += 8)
	{
		mem_read(data, buf + len, 4);
		if (*((unsigned long*)&buf[len]) == 0xFFFFFFFF)
			break;
		mem_read(data, buf + len + 4, 4);
	}
	if (len == BUFLEN)
	{ // Exhausted the buffer and still no terminator. Prevents the buffer overflow "Queuecrush".
		fprintf(stderr, "Snapshot event queue terminator not reached.\n");
		warn_savestate("Savestate error", "Event queue too long (Savestate corrupted?)");
		goto cleanup;
	}
	load_eventqueue_infos(buf);

	BOOL movieSnapshot;
	mem_read(data, &movieSnapshot, sizeof(movieSnapshot));
	if (VCR_isActive() && !movieSnapshot)
	{
		fprintf(stderr, "Can't load a non-movie snapshot while a movie is active.\n");
		savestates_job_success = FALSE;
		//goto failedLoad;
	}

	if (movieSnapshot) // even if a movie isn't active we still want to parse through this in case other stuff is added later on in the save format
	{
		unsigned long movieInputDataSize = 0;
		mem_read(data, &movieInputDataSize, sizeof(movieInputDataSize));
		if (movieInputDataSize > data_size - data_pos)
			goto cleanup;
		char* local_movie_data = (char*)malloc(movieInputDataSize * sizeof(char));
		int readBytes = -1;
		if (local_movie_data)
		{
			mem_read(data, local_movie_data, movieInputDataSize);
			readBytes = movieInputDataSize;
		}
		if (readBytes != movieInputDataSize)
		{
			fprintf(stderr, "Corrupt movie snapshot.\n");
			if (local_movie_data)
				free(local_movie_data);
			goto cleanup;
		}
		int code = VCR_movieUnfreeze(local_movie_data, movieInputDataSize);
		if (local_movie_data)
			free(local_movie_data);
		if (code != SUCCESS && !VCR_isIdle())
		{
			bool stop = false;
			char errStr[1024];
			strcpy(errStr, "Failed to load movie snapshot,\n");
			switch (code)
			{
			case NOT_FROM_THIS_MOVIE:
				strcat(errStr, "snapshot not from this movie\n");
				break;
			case NOT_FROM_A_MOVIE:
				strcat(errStr, "not a movie snapshot\n");
				break;// shouldn't get here...
			case INVALID_FRAME:
				strcat(errStr, "invalid frame number\n");
				break;
			case WRONG_FORMAT:
				strcat(errStr, "wrong format\n");
				stop = true;
				break;
			}
			if (savestates_ignore_nonmovie_warnings)
			{
				display_status("Warning: mismatched savestate\n");
			}
			else
			{
				printWarning(errStr);
				if (stop && VCR_isRecording()) VCR_stopRecord(1);
				else if (stop) VCR_stopPlayback();
				goto cleanup;
			}
		}
	}
	else // loading a non-movie snapshot from a movie
	{
		if (VCR_isActive() && savestates_ignore_nonmovie_warnings)
		{
			display_status("Warning: non-movie savestate\n");
		}
		else if (VCR_isActive() && !silence_not_found_error && !lockNoStWarn)
		{
			if (MessageBox(NULL, "This savestate isn't from this movie, do you want to load it? (will desync your movie)", "Warning", MB_YESNO | MB_ICONWARNING) == 7)
			{
				printf("[VCR]: Warning: The movie has been stopped to load this non-movie snapshot.\n");
				if (VCR_isPlaying())
					VCR_stopPlayback();
				else
					VCR_stopRecord(1);
			}
			lockNoStWarn = false; //reset
		}
	}
	AtLoadStateLuaCallback();
	//extern long m_currentSample;
	//printf(".st frame: %d\n", m_currentSample);
	//printf("--------st end-----------\n");

	free(data);
	return;

cleanup:
	if (lz4_ctx) LZ4F_freeDecompressionContext(lz4_ctx);
	if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
	free(src_buf);
	free(data);
	savestates_job_success = FALSE;
}
