#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <SDL3/SDL.h>
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "wyn_compat.h"
#include "wyn_internal.h"
#include "shellapi.h"
#include "mmsystem.h"

extern UINT GetWindowsDirectory(LPSTR lpBuffer, UINT uSize);
extern BOOL SystemParametersInfo(UINT uiAction, UINT uiParam, void *pvParam, UINT fWinIni);

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static int              g_audio_init_tried = 0;
static int              g_audio_ok = 0;
static SDL_AudioStream *g_snd_stream = NULL;
static Uint8           *g_snd_buf = NULL;
static Uint32           g_snd_len = 0;
static int              g_snd_loop = 0;
static Uint64           g_snd_end_ms = 0;
static int              g_sounds_seeded = 0;

static void seed_default_sounds_ini(void) {
    if (g_sounds_seeded) return;
    g_sounds_seeded = 1;
    char existing[64];
    if (GetProfileString("sounds", NULL, "", existing, (int)sizeof(existing)) > 0) {
        return;
    }
    WriteProfileString("sounds", "SystemDefault",     "ding.wav,Default Beep");
    WriteProfileString("sounds", "SystemAsterisk",    "chord.wav,Asterisk");
    WriteProfileString("sounds", "SystemExclamation", "chord.wav,Exclamation");
    WriteProfileString("sounds", "SystemHand",        "chord.wav,Critical Stop");
    WriteProfileString("sounds", "SystemQuestion",    "chord.wav,Question");
    WriteProfileString("sounds", "SystemStart",       "tada.wav,Windows Start");
    WriteProfileString("sounds", "SystemExit",        "chimes.wav,Windows Exit");

    /* Link original Win3.1 WAVs into ~/.config/wynland/ so SND.CPL lists them out of the box. */
    char cfg_dir[512];
    if (GetWindowsDirectory(cfg_dir, (UINT)sizeof(cfg_dir)) > 0) {
        static const char *const k_wavs[] = { "chimes.wav", "chord.wav", "ding.wav", "tada.wav", NULL };
        for (int i = 0; k_wavs[i]; ++i) {
            char dst[1024], src[PATH_MAX];
            snprintf(dst, sizeof(dst), "%s/%s", cfg_dir, k_wavs[i]);
            struct stat st;
            if (lstat(dst, &st) == 0) continue;
            if (wyn_audio_resolve_sound_file(k_wavs[i], src, sizeof(src))) {
                char abs_src[PATH_MAX];
                const char *link_target = realpath(src, abs_src) ? abs_src : src;
                (void)symlink(link_target, dst);
            }
        }
    }
}

static int ensure_audio(void) {
    if (getenv("WYN_NO_SOUND")) return 0;
    if (g_audio_init_tried) return g_audio_ok;
    g_audio_init_tried = 1;
    if (!SDL_WasInit(SDL_INIT_AUDIO)) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            return 0;
        }
    }
    g_audio_ok = 1;
    return 1;
}

static void stop_current_sound(void) {
    if (g_snd_stream) {
        SDL_DestroyAudioStream(g_snd_stream);
        g_snd_stream = NULL;
    }
    if (g_snd_buf) {
        SDL_free(g_snd_buf);
        g_snd_buf = NULL;
    }
    g_snd_len = 0;
    g_snd_loop = 0;
    g_snd_end_ms = 0;
}

void wyn_audio_shutdown(void) {
    stop_current_sound();
    if (g_audio_ok && SDL_WasInit(SDL_INIT_AUDIO)) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    g_audio_ok = 0;
    g_audio_init_tried = 0;
}

static int try_sound_candidate(const char *cand, char *out, size_t out_sz) {
    struct stat st;
    if (cand && cand[0] && stat(cand, &st) == 0 && S_ISREG(st.st_mode)) {
        snprintf(out, out_sz, "%s", cand);
        return 1;
    }
    return 0;
}

int wyn_audio_resolve_sound_file(const char *name, char *out, size_t out_sz) {
    if (!name || !name[0] || !out || out_sz == 0) return 0;

    /* Copy and normalize slashes, strip optional Windows drive prefix. */
    char clean[PATH_MAX];
    snprintf(clean, sizeof(clean), "%s", name);
    const char *src = clean;
    if (isalpha((unsigned char)clean[0]) && clean[1] == ':' &&
        (clean[2] == '\\' || clean[2] == '/')) {
        src = clean + 2;
    }
    for (char *p = clean; *p; ++p) {
        if (*p == '\\') *p = '/';
    }

    if (try_sound_candidate(src, out, out_sz)) return 1;

    char base[256];
    const char *sl = strrchr(src, '/');
    snprintf(base, sizeof(base), "%s", sl ? sl + 1 : src);
    for (char *p = base; *p; ++p) *p = (char)tolower((unsigned char)*p);

    static const char *const k_dirs[] = {
        ".",
        "build/extracted/sonic/resource",
        "/usr/share/wynland/sounds",
        NULL
    };
    char cand[PATH_MAX];
    for (int i = 0; k_dirs[i]; ++i) {
        int n = snprintf(cand, sizeof(cand), "%s/%s", k_dirs[i], base);
        if (n > 0 && (size_t)n < sizeof(cand) && try_sound_candidate(cand, out, out_sz)) return 1;
        /* Also try adding .wav when omitted. */
        if (!strchr(base, '.')) {
            n = snprintf(cand, sizeof(cand), "%s/%s.wav", k_dirs[i], base);
            if (n > 0 && (size_t)n < sizeof(cand) && try_sound_candidate(cand, out, out_sz)) return 1;
        }
    }

    const char *self = wyn_get_app_exe_path();
    if (self && self[0]) {
        char dir[512];
        snprintf(dir, sizeof(dir), "%s", self);
        char *d = strrchr(dir, '/');
        if (d) {
            *d = '\0';
            int n = snprintf(cand, sizeof(cand), "%s/../../build/extracted/sonic/resource/%s", dir, base);
            if (n > 0 && (size_t)n < sizeof(cand) && try_sound_candidate(cand, out, out_sz)) return 1;
            if (!strchr(base, '.')) {
                n = snprintf(cand, sizeof(cand), "%s/../../build/extracted/sonic/resource/%s.wav", dir, base);
                if (n > 0 && (size_t)n < sizeof(cand) && try_sound_candidate(cand, out, out_sz)) return 1;
            }
        }
    }

    char cfg_dir[512];
    if (GetWindowsDirectory(cfg_dir, (UINT)sizeof(cfg_dir)) > 0) {
        int n = snprintf(cand, sizeof(cand), "%s/%s", cfg_dir, base);
        if (n > 0 && (size_t)n < sizeof(cand) && try_sound_candidate(cand, out, out_sz)) return 1;
    }
    return 0;
}

static int lookup_sound_event(const char *name, char *out, size_t out_sz) {
    seed_default_sounds_ini();
    char val[256];
    if (GetProfileString("sounds", name, "", val, (int)sizeof(val)) <= 0) {
        return 0;
    }
    char *comma = strchr(val, ',');
    if (comma) *comma = '\0';
    char *p = val;
    while (*p == ' ' || *p == '\t') p++;
    size_t len = strlen(p);
    while (len > 0 && (p[len - 1] == ' ' || p[len - 1] == '\t')) p[--len] = '\0';
    if (!p[0] || strcasecmp(p, "<none>") == 0) return 0;
    snprintf(out, out_sz, "%s", p);
    return 1;
}

static int play_wav_stream(SDL_AudioSpec *spec, Uint8 *buf, Uint32 len, UINT uFlags) {
    if (!ensure_audio() || !spec || !buf || len == 0) {
        if (buf) SDL_free(buf);
        return 0;
    }

    if ((uFlags & SND_NOSTOP) && g_snd_stream && SDL_GetTicks() < g_snd_end_ms) {
        SDL_free(buf);
        return 0;
    }
    stop_current_sound();

    SDL_AudioStream *st = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                                      spec, NULL, NULL);
    if (!st) {
        SDL_free(buf);
        return 0;
    }
    if (!SDL_PutAudioStreamData(st, buf, (int)len) || !SDL_FlushAudioStream(st) ||
        !SDL_ResumeAudioStreamDevice(st)) {
        SDL_DestroyAudioStream(st);
        SDL_free(buf);
        return 0;
    }

    int frame_bytes = SDL_AUDIO_FRAMESIZE(*spec);
    Uint64 dur_ms = 250;
    if (frame_bytes > 0 && spec->freq > 0) {
        dur_ms = ((Uint64)(len / (Uint32)frame_bytes) * 1000ULL) / (Uint64)spec->freq;
        dur_ms += 40;
    }
    if (dur_ms > 10000) dur_ms = 10000;

    g_snd_stream = st;
    g_snd_buf = buf;
    g_snd_len = len;
    g_snd_loop = (uFlags & SND_LOOP) != 0;
    g_snd_end_ms = SDL_GetTicks() + dur_ms;

    if (!(uFlags & SND_ASYNC)) {
        Uint64 deadline = g_snd_end_ms;
        if (deadline - SDL_GetTicks() > 2500) {
            deadline = SDL_GetTicks() + 2500;
        }
        while (SDL_GetTicks() < deadline) {
            if (SDL_GetAudioStreamQueued(st) <= 0) break;
            SDL_Delay(15);
        }
        stop_current_sound();
    }
    return 1;
}

BOOL WINAPI sndPlaySound(LPCSTR lpszSoundName, UINT uFlags) {
    if (!lpszSoundName || !lpszSoundName[0]) {
        stop_current_sound();
        return TRUE;
    }

    if (uFlags & SND_MEMORY) {
        /* Caller passes pointer to a RIFF/WAVE buffer in memory. */
        const Uint8 *mem = (const Uint8 *)lpszSoundName;
        if (memcmp(mem, "RIFF", 4) != 0) return FALSE;
        Uint32 riff_sz = (Uint32)mem[4] | ((Uint32)mem[5] << 8) |
                         ((Uint32)mem[6] << 16) | ((Uint32)mem[7] << 24);
        SDL_IOStream *io = SDL_IOFromConstMem(mem, (size_t)riff_sz + 8U);
        if (!io) return FALSE;
        SDL_AudioSpec spec;
        Uint8 *buf = NULL;
        Uint32 len = 0;
        if (!SDL_LoadWAV_IO(io, true, &spec, &buf, &len)) return FALSE;
        return play_wav_stream(&spec, buf, len, uFlags) ? TRUE : FALSE;
    }

    char ev_file[256];
    const char *target = lpszSoundName;
    if (lookup_sound_event(lpszSoundName, ev_file, sizeof(ev_file))) {
        target = ev_file;
    }

    char resolved[PATH_MAX];
    if (!wyn_audio_resolve_sound_file(target, resolved, sizeof(resolved))) {
        if (!(uFlags & SND_NODEFAULT) && strcasecmp(lpszSoundName, "SystemDefault") != 0) {
            if (lookup_sound_event("SystemDefault", ev_file, sizeof(ev_file)) &&
                wyn_audio_resolve_sound_file(ev_file, resolved, sizeof(resolved))) {
                /* fall through to play SystemDefault */
            } else {
                return FALSE;
            }
        } else {
            return FALSE;
        }
    }

    SDL_AudioSpec spec;
    Uint8 *buf = NULL;
    Uint32 len = 0;
    if (!SDL_LoadWAV(resolved, &spec, &buf, &len)) {
        return FALSE;
    }
    return play_wav_stream(&spec, buf, len, uFlags) ? TRUE : FALSE;
}

void wyn_audio_message_beep(UINT uType) {
    int beep_on = 1;
    SystemParametersInfo(SPI_GETBEEP, 0, &beep_on, 0);
    if (!beep_on) return;

    const char *event_name = "SystemDefault";
    switch (uType & 0x00F0U) {
        case MB_ICONHAND:        event_name = "SystemHand"; break;
        case MB_ICONQUESTION:    event_name = "SystemQuestion"; break;
        case MB_ICONEXCLAMATION: event_name = "SystemExclamation"; break;
        case MB_ICONASTERISK:    event_name = "SystemAsterisk"; break;
        default:                 event_name = "SystemDefault"; break;
    }
    (void)sndPlaySound(event_name, SND_ASYNC | SND_NODEFAULT);
}

void wyn_audio_maybe_play_startup(void) {
    seed_default_sounds_ini();
    const char *self = wyn_get_app_exe_path();
    if (!self) return;
    const char *base = strrchr(self, '/');
    base = base ? base + 1 : self;
    if (strcasecmp(base, "progman") == 0) {
        (void)sndPlaySound("SystemStart", SND_ASYNC | SND_NODEFAULT);
    }
}

UINT WINAPI waveOutGetNumDevs(void) {
    return ensure_audio() ? 1 : 0;
}

UINT WINAPI waveInGetNumDevs(void) {
    return ensure_audio() ? 1 : 0;
}
