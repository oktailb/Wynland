#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <SDL3/SDL.h>
#include <ctype.h>
#include <fcntl.h>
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
    if (GetProfileString("sounds", NULL, "", existing, (int)sizeof(existing)) <= 0) {
        WriteProfileString("sounds", "SystemDefault",     "ding.wav,Default Beep");
        WriteProfileString("sounds", "SystemAsterisk",    "chord.wav,Asterisk");
        WriteProfileString("sounds", "SystemExclamation", "chord.wav,Exclamation");
        WriteProfileString("sounds", "SystemHand",        "chord.wav,Critical Stop");
        WriteProfileString("sounds", "SystemQuestion",    "chord.wav,Question");
        WriteProfileString("sounds", "SystemStart",       "tada.wav,Windows Start");
        WriteProfileString("sounds", "SystemExit",        "chimes.wav,Windows Exit");
    }

    /* Register built-in waveaudio MCI device for Media Player. */
    char mci_chk[64];
    if (GetPrivateProfileString("mci", "waveaudio", "", mci_chk, (int)sizeof(mci_chk), "system.ini") <= 0) {
        WritePrivateProfileString("mci", "waveaudio", "mciwave.drv", "system.ini");
    }
    if (GetProfileString("mci extensions", "wav", "", mci_chk, (int)sizeof(mci_chk)) <= 0) {
        WriteProfileString("mci extensions", "wav", "WaveAudio");
    }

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
    const char *leaf = sl ? sl + 1 : src;
    size_t leaf_len = strlen(leaf);
    if (leaf_len >= sizeof(base)) leaf_len = sizeof(base) - 1;
    memcpy(base, leaf, leaf_len);
    base[leaf_len] = '\0';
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

UINT WINAPI midiOutGetNumDevs(void) { return 0; }
UINT WINAPI midiInGetNumDevs(void)  { return 0; }
UINT WINAPI auxGetNumDevs(void)     { return 0; }

/* ---- MCI waveaudio driver backed by SDL3 audio (for original sonic/mplayer) ---- */
typedef struct WynMciDevice {
    int              in_use;
    UINT             id;
    char             path[PATH_MAX];
    SDL_AudioSpec    spec;
    Uint8           *buf;
    Uint32           len;
    Uint32           pos_bytes;
    Uint32           length_ms;
    Uint32           pos_ms;
    UINT             time_format; /* MCI_FORMAT_MILLISECONDS etc. */
    int              playing;
    int              paused;
    Uint64           play_start_tick;
    Uint32           play_start_ms;
    SDL_AudioStream *stream;
} WynMciDevice;

static WynMciDevice g_mci_devs[8];

static WynMciDevice *mci_get_dev(UINT id) {
    if (id == 0 || id > 8 || !g_mci_devs[id - 1].in_use) return NULL;
    return &g_mci_devs[id - 1];
}

static void mci_update_clock(WynMciDevice *d) {
    if (!d || !d->playing || d->paused) return;
    Uint64 elapsed = SDL_GetTicks() - d->play_start_tick;
    Uint32 cur = d->play_start_ms + (Uint32)elapsed;
    if (cur >= d->length_ms) {
        d->pos_ms = d->length_ms;
        d->playing = 0;
        d->paused = 0;
        if (d->stream) {
            SDL_DestroyAudioStream(d->stream);
            d->stream = NULL;
        }
    } else {
        d->pos_ms = cur;
    }
}

static void mci_stop_stream(WynMciDevice *d) {
    if (!d) return;
    mci_update_clock(d);
    if (d->stream) {
        SDL_DestroyAudioStream(d->stream);
        d->stream = NULL;
    }
    d->playing = 0;
    d->paused = 0;
}

static DWORD mci_start_play(WynMciDevice *d, Uint32 from_ms) {
    if (!d || !d->buf || d->len == 0) return MCIERR_FILE_NOT_FOUND;
    if (!ensure_audio()) return MCIERR_HARDWARE;
    mci_stop_stream(d);
    if (from_ms > d->length_ms) from_ms = d->length_ms;
    int fsz = SDL_AUDIO_FRAMESIZE(d->spec);
    if (fsz <= 0) fsz = 1;
    Uint32 byte_off = 0;
    if (d->spec.freq > 0) {
        Uint64 frames = ((Uint64)from_ms * (Uint64)d->spec.freq) / 1000ULL;
        byte_off = (Uint32)(frames * (Uint64)fsz);
        if (byte_off > d->len) byte_off = d->len;
    }
    SDL_AudioStream *st = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                                      &d->spec, NULL, NULL);
    if (!st) return MCIERR_HARDWARE;
    if (byte_off < d->len) {
        (void)SDL_PutAudioStreamData(st, d->buf + byte_off, (int)(d->len - byte_off));
    }
    (void)SDL_FlushAudioStream(st);
    (void)SDL_ResumeAudioStreamDevice(st);
    d->stream = st;
    d->pos_ms = from_ms;
    d->play_start_ms = from_ms;
    d->play_start_tick = SDL_GetTicks();
    d->playing = 1;
    d->paused = 0;
    return 0;
}

static int mci_load_wav(WynMciDevice *d, const char *elem) {
    char resolved[PATH_MAX];
    if (!wyn_audio_resolve_sound_file(elem, resolved, sizeof(resolved))) {
        return 0;
    }
    SDL_AudioSpec spec;
    Uint8 *buf = NULL;
    Uint32 len = 0;
    if (!SDL_LoadWAV(resolved, &spec, &buf, &len)) {
        return 0;
    }
    if (d->buf) SDL_free(d->buf);
    d->spec = spec;
    d->buf = buf;
    d->len = len;
    snprintf(d->path, sizeof(d->path), "%s", resolved);
    int fsz = SDL_AUDIO_FRAMESIZE(spec);
    if (fsz > 0 && spec.freq > 0) {
        d->length_ms = (Uint32)(((Uint64)(len / (Uint32)fsz) * 1000ULL) / (Uint64)spec.freq);
    } else {
        d->length_ms = 0;
    }
    d->pos_ms = 0;
    return 1;
}

DWORD wyn_mci_send_command(UINT uDeviceID, UINT uMessage, DWORD dwParam1, uintptr_t dwParam2) {
    switch (uMessage) {
        case MCI_OPEN: {
            LPMCI_OPEN_PARMS op = (LPMCI_OPEN_PARMS)dwParam2;
            if (!op) return MCIERR_NULL_PARAMETER_BLOCK;
            int slot = -1;
            for (int i = 0; i < 8; ++i) {
                if (!g_mci_devs[i].in_use) { slot = i; break; }
            }
            if (slot < 0) return MCIERR_OUT_OF_MEMORY;
            WynMciDevice *d = &g_mci_devs[slot];
            memset(d, 0, sizeof(*d));
            d->in_use = 1;
            d->id = (UINT)(slot + 1);
            d->time_format = MCI_FORMAT_MILLISECONDS;

            const char *dtype = ((dwParam1 & MCI_OPEN_TYPE) && !(dwParam1 & MCI_OPEN_TYPE_ID))
                ? op->lpstrDeviceType : NULL;
            if (dtype && strcasecmp(dtype, "waveaudio") != 0 &&
                strcasecmp(dtype, "sound") != 0 &&
                strncasecmp(dtype, "mciwave", 7) != 0) {
                d->in_use = 0;
                return MCIERR_INVALID_DEVICE_NAME;
            }
            if ((dwParam1 & MCI_OPEN_ELEMENT) && !(dwParam1 & MCI_OPEN_ELEMENT_ID) &&
                op->lpstrElementName && op->lpstrElementName[0]) {
                if (!mci_load_wav(d, op->lpstrElementName)) {
                    d->in_use = 0;
                    return MCIERR_FILE_NOT_FOUND;
                }
            }
            op->wDeviceID = (WORD)d->id;
            return 0;
        }
        case MCI_CLOSE: {
            WynMciDevice *d = mci_get_dev(uDeviceID);
            if (!d) return MCIERR_INVALID_DEVICE_ID;
            mci_stop_stream(d);
            if (d->buf) { SDL_free(d->buf); d->buf = NULL; }
            d->in_use = 0;
            return 0;
        }
        case MCI_GETDEVCAPS: {
            LPMCI_GETDEVCAPS_PARMS cp = (LPMCI_GETDEVCAPS_PARMS)dwParam2;
            if (!cp) return MCIERR_NULL_PARAMETER_BLOCK;
            switch (cp->dwItem) {
                case MCI_GETDEVCAPS_CAN_PLAY:        cp->dwReturn = 1; return 0;
                case MCI_GETDEVCAPS_CAN_EJECT:       cp->dwReturn = 0; return 0;
                case MCI_GETDEVCAPS_CAN_RECORD:      cp->dwReturn = 1; return 0;
                case MCI_GETDEVCAPS_COMPOUND_DEVICE: cp->dwReturn = 1; return 0;
                case MCI_GETDEVCAPS_USES_FILES:      cp->dwReturn = 1; return 0;
                case MCI_GETDEVCAPS_HAS_AUDIO:       cp->dwReturn = 1; return 0;
                case MCI_GETDEVCAPS_HAS_VIDEO:       cp->dwReturn = 0; return 0;
                case MCI_GETDEVCAPS_DEVICE_TYPE:     cp->dwReturn = MCI_DEVTYPE_WAVEFORM_AUDIO; return 0;
                default:                             cp->dwReturn = 0; return 0;
            }
        }
        case MCI_INFO: {
            LPMCI_INFO_PARMS ip = (LPMCI_INFO_PARMS)dwParam2;
            if (!ip || !ip->lpstrReturn || ip->dwRetSize == 0) return MCIERR_NULL_PARAMETER_BLOCK;
            if (dwParam1 & MCI_INFO_PRODUCT) {
                snprintf(ip->lpstrReturn, (size_t)ip->dwRetSize, "Sound");
                return 0;
            }
            WynMciDevice *d = mci_get_dev(uDeviceID);
            snprintf(ip->lpstrReturn, (size_t)ip->dwRetSize, "%s", d ? d->path : "");
            return 0;
        }
        case MCI_SYSINFO: {
            LPMCI_SYSINFO_PARMS sp = (LPMCI_SYSINFO_PARMS)dwParam2;
            if (!sp || !sp->lpstrReturn || sp->dwRetSize == 0) return MCIERR_NULL_PARAMETER_BLOCK;
            snprintf(sp->lpstrReturn, (size_t)sp->dwRetSize, "waveaudio");
            return 0;
        }
        case MCI_SET: {
            WynMciDevice *d = mci_get_dev(uDeviceID);
            LPMCI_SET_PARMS sp = (LPMCI_SET_PARMS)dwParam2;
            if (!d || !sp) return 0;
            if (dwParam1 & MCI_SET_TIME_FORMAT) {
                d->time_format = (UINT)sp->dwTimeFormat;
            }
            return 0;
        }
        case MCI_STATUS: {
            WynMciDevice *d = mci_get_dev(uDeviceID);
            LPMCI_STATUS_PARMS sp = (LPMCI_STATUS_PARMS)dwParam2;
            if (!d || !sp) return MCIERR_INVALID_DEVICE_ID;
            mci_update_clock(d);
            switch (sp->dwItem) {
                case MCI_STATUS_LENGTH:      sp->dwReturn = d->length_ms; return 0;
                case MCI_STATUS_POSITION:    sp->dwReturn = d->pos_ms; return 0;
                case MCI_STATUS_READY:       sp->dwReturn = (d->buf != NULL) ? 1 : 0; return 0;
                case MCI_STATUS_TIME_FORMAT: sp->dwReturn = d->time_format; return 0;
                case MCI_STATUS_NUMBER_OF_TRACKS: sp->dwReturn = 1; return 0;
                case MCI_STATUS_MEDIA_PRESENT:    sp->dwReturn = (d->buf != NULL) ? 1 : 0; return 0;
                case MCI_STATUS_MODE:
                    if (d->playing && !d->paused) sp->dwReturn = MCI_MODE_PLAY;
                    else if (d->paused) sp->dwReturn = MCI_MODE_PAUSE;
                    else sp->dwReturn = MCI_MODE_STOP;
                    return 0;
                default: sp->dwReturn = 0; return 0;
            }
        }
        case MCI_PLAY: {
            WynMciDevice *d = mci_get_dev(uDeviceID);
            LPMCI_PLAY_PARMS pp = (LPMCI_PLAY_PARMS)dwParam2;
            if (!d) return MCIERR_INVALID_DEVICE_ID;
            Uint32 from_ms = (pp && (dwParam1 & MCI_FROM)) ? (Uint32)pp->dwFrom : d->pos_ms;
            if (from_ms >= d->length_ms) from_ms = 0;
            return mci_start_play(d, from_ms);
        }
        case MCI_PAUSE: {
            WynMciDevice *d = mci_get_dev(uDeviceID);
            if (!d) return MCIERR_INVALID_DEVICE_ID;
            mci_update_clock(d);
            if (d->stream) SDL_PauseAudioStreamDevice(d->stream);
            d->paused = 1;
            return 0;
        }
        case MCI_STOP: {
            WynMciDevice *d = mci_get_dev(uDeviceID);
            if (!d) return MCIERR_INVALID_DEVICE_ID;
            mci_stop_stream(d);
            return 0;
        }
        case MCI_SEEK: {
            WynMciDevice *d = mci_get_dev(uDeviceID);
            LPMCI_SEEK_PARMS sp = (LPMCI_SEEK_PARMS)dwParam2;
            if (!d) return MCIERR_INVALID_DEVICE_ID;
            mci_stop_stream(d);
            if (dwParam1 & MCI_SEEK_TO_START) d->pos_ms = 0;
            else if (dwParam1 & MCI_SEEK_TO_END) d->pos_ms = d->length_ms;
            else if (sp && (dwParam1 & MCI_TO)) {
                d->pos_ms = (sp->dwTo > d->length_ms) ? d->length_ms : (Uint32)sp->dwTo;
            }
            return 0;
        }
        default:
            return 0;
    }
}

DWORD WINAPI mciSendCommand(UINT uDeviceID, UINT uMessage, DWORD dwParam1, DWORD dwParam2) {
    return wyn_mci_send_command(uDeviceID, uMessage, dwParam1, (uintptr_t)dwParam2);
}

DWORD WINAPI mciSendString(LPCSTR lpstrCommand, LPSTR lpstrReturnString,
                           UINT uReturnLength, HWND hwndCallback) {
    (void)hwndCallback;
    if (lpstrReturnString && uReturnLength > 0) lpstrReturnString[0] = '\0';
    if (!lpstrCommand) return MCIERR_INVALID_DEVICE_ID;
    if (strncasecmp(lpstrCommand, "status ", 7) == 0 && lpstrReturnString && uReturnLength > 0) {
        for (int i = 0; i < 8; ++i) {
            if (g_mci_devs[i].in_use) {
                mci_update_clock(&g_mci_devs[i]);
                const char *mode = g_mci_devs[i].paused ? "paused"
                    : (g_mci_devs[i].playing ? "playing" : "stopped");
                snprintf(lpstrReturnString, (size_t)uReturnLength, "%s", mode);
                return 0;
            }
        }
    }
    return 0;
}

BOOL WINAPI mciGetErrorString(DWORD wError, LPSTR lpstrBuffer, UINT uLength) {
    if (!lpstrBuffer || uLength == 0) return FALSE;
    const char *msg = "MCI device error.";
    switch (wError) {
        case 0: msg = "No error."; break;
        case MCIERR_FILE_NOT_FOUND: msg = "The specified file was not found."; break;
        case MCIERR_INVALID_DEVICE_ID: msg = "Invalid device identifier."; break;
        case MCIERR_INVALID_DEVICE_NAME: msg = "Device not available on this system."; break;
        case MCIERR_HARDWARE: msg = "Audio hardware is not available."; break;
        default: break;
    }
    snprintf(lpstrBuffer, (size_t)uLength, "%s", msg);
    return TRUE;
}

/* ---- MMIO (RIFF/WAVE file I/O) for original sonic/soundrec ---- */
typedef struct WynMmio {
    int   in_use;
    int   fd;
    char *mem_buf;
    long  mem_pos;
    long  mem_len;
    int   is_mem;
} WynMmio;

static WynMmio g_mmio[16];

static WynMmio *mmio_get(HMMIO h) {
    int idx = (int)h - 1;
    if (idx < 0 || idx >= 16 || !g_mmio[idx].in_use) return NULL;
    return &g_mmio[idx];
}

static long mmio_cur_pos(WynMmio *m) {
    if (m->is_mem) return m->mem_pos;
    return (long)lseek(m->fd, 0, SEEK_CUR);
}

static long mmio_do_seek(WynMmio *m, long off, int origin) {
    if (m->is_mem) {
        long np = (origin == SEEK_CUR) ? m->mem_pos + off
                : (origin == SEEK_END) ? m->mem_len + off : off;
        if (np < 0) np = 0;
        if (np > m->mem_len) np = m->mem_len;
        m->mem_pos = np;
        return np;
    }
    return (long)lseek(m->fd, (off_t)off, origin);
}

HMMIO WINAPI mmioOpen(LPSTR szFileName, LPMMIOINFO lpmmioinfo, DWORD dwOpenFlags) {
    int slot = -1;
    for (int i = 0; i < 16; ++i) {
        if (!g_mmio[i].in_use) { slot = i; break; }
    }
    if (slot < 0) return 0;
    WynMmio *m = &g_mmio[slot];
    memset(m, 0, sizeof(*m));
    m->fd = -1;

    if (lpmmioinfo && lpmmioinfo->fccIOProc == FOURCC_MEM) {
        m->is_mem = 1;
        m->mem_buf = lpmmioinfo->pchBuffer;
        m->mem_len = lpmmioinfo->cchBuffer;
        m->mem_pos = 0;
        m->in_use = 1;
        return (HMMIO)(slot + 1);
    }

    if (!szFileName || !szFileName[0]) {
        if (lpmmioinfo) lpmmioinfo->wErrorRet = MMIOERR_FILENOTFOUND;
        return 0;
    }

    if (dwOpenFlags & MMIO_EXIST) {
        return (access(szFileName, F_OK) == 0) ? (HMMIO)1 : 0;
    }

    int flags = O_RDONLY;
    if (dwOpenFlags & MMIO_WRITE) flags = O_WRONLY;
    else if (dwOpenFlags & MMIO_READWRITE) flags = O_RDWR;
    if (dwOpenFlags & MMIO_CREATE) {
        flags |= O_CREAT | O_TRUNC;
        if ((flags & O_ACCMODE) == O_RDONLY) flags = (flags & ~O_ACCMODE) | O_RDWR;
    }
    int fd = open(szFileName, flags, 0644);
    if (fd < 0) {
        if (lpmmioinfo) lpmmioinfo->wErrorRet = MMIOERR_CANNOTOPEN;
        return 0;
    }
    m->fd = fd;
    m->in_use = 1;
    return (HMMIO)(slot + 1);
}

UINT WINAPI mmioClose(HMMIO hmmio, UINT uFlags) {
    WynMmio *m = mmio_get(hmmio);
    if (!m) return MMIOERR_CANNOTOPEN;
    if (!m->is_mem && !(uFlags & MMIO_FHOPEN) && m->fd >= 0) {
        close(m->fd);
    }
    m->in_use = 0;
    return 0;
}

LONG WINAPI mmioRead(HMMIO hmmio, char *pch, LONG cch) {
    WynMmio *m = mmio_get(hmmio);
    if (!m || !pch || cch < 0) return -1;
    if (m->is_mem) {
        long avail = m->mem_len - m->mem_pos;
        if (avail < 0) avail = 0;
        long take = (cch < avail) ? cch : avail;
        if (take > 0 && m->mem_buf) memcpy(pch, m->mem_buf + m->mem_pos, (size_t)take);
        m->mem_pos += take;
        return (LONG)take;
    }
    ssize_t n = read(m->fd, pch, (size_t)cch);
    return (n < 0) ? -1 : (LONG)n;
}

LONG WINAPI mmioWrite(HMMIO hmmio, const char *pch, LONG cch) {
    WynMmio *m = mmio_get(hmmio);
    if (!m || !pch || cch < 0) return -1;
    if (m->is_mem) {
        long avail = m->mem_len - m->mem_pos;
        if (avail < 0) avail = 0;
        long put = (cch < avail) ? cch : avail;
        if (put > 0 && m->mem_buf) memcpy(m->mem_buf + m->mem_pos, pch, (size_t)put);
        m->mem_pos += put;
        return (LONG)put;
    }
    ssize_t n = write(m->fd, pch, (size_t)cch);
    return (n < 0) ? -1 : (LONG)n;
}

LONG WINAPI mmioSeek(HMMIO hmmio, LONG lOffset, int iOrigin) {
    WynMmio *m = mmio_get(hmmio);
    if (!m) return -1;
    return (LONG)mmio_do_seek(m, lOffset, iOrigin);
}

UINT WINAPI mmioGetInfo(HMMIO hmmio, LPMMIOINFO lpmmioinfo, UINT uFlags) {
    (void)uFlags;
    WynMmio *m = mmio_get(hmmio);
    if (!m || !lpmmioinfo) return MMIOERR_CANNOTOPEN;
    memset(lpmmioinfo, 0, sizeof(*lpmmioinfo));
    lpmmioinfo->hmmio = hmmio;
    lpmmioinfo->pchBuffer = m->mem_buf;
    lpmmioinfo->cchBuffer = m->mem_len;
    lpmmioinfo->pchNext = m->mem_buf ? m->mem_buf + m->mem_pos : NULL;
    lpmmioinfo->pchEndRead = m->mem_buf ? m->mem_buf + m->mem_len : NULL;
    lpmmioinfo->pchEndWrite = m->mem_buf ? m->mem_buf + m->mem_len : NULL;
    lpmmioinfo->lDiskOffset = (LONG)mmio_cur_pos(m);
    return 0;
}

UINT WINAPI mmioDescend(HMMIO hmmio, LPMMCKINFO lpck, const MMCKINFO *lpckParent, UINT uFlags) {
    WynMmio *m = mmio_get(hmmio);
    if (!m || !lpck) return MMIOERR_CANNOTOPEN;
    FOURCC want_id = lpck->ckid;
    FOURCC want_fcc = lpck->fccType;
    long limit = 0;
    if (lpckParent) {
        limit = (long)lpckParent->dwDataOffset + (long)lpckParent->cksize;
    }
    for (;;) {
        long pos = mmio_cur_pos(m);
        if (lpckParent && pos + 8 > limit) return MMIOERR_CHUNKNOTFOUND;
        uint8_t hdr[8];
        if (mmioRead(hmmio, (char *)hdr, 8) != 8) return MMIOERR_CHUNKNOTFOUND;
        FOURCC id = (FOURCC)hdr[0] | ((FOURCC)hdr[1] << 8) | ((FOURCC)hdr[2] << 16) | ((FOURCC)hdr[3] << 24);
        DWORD sz = (DWORD)hdr[4] | ((DWORD)hdr[5] << 8) | ((DWORD)hdr[6] << 16) | ((DWORD)hdr[7] << 24);
        lpck->ckid = id;
        lpck->cksize = sz;
        lpck->dwDataOffset = (DWORD)(pos + 8);
        lpck->fccType = 0;
        lpck->dwFlags = 0;
        if (id == FOURCC_RIFF || id == FOURCC_LIST) {
            uint8_t ft[4];
            if (mmioRead(hmmio, (char *)ft, 4) != 4) return MMIOERR_CHUNKNOTFOUND;
            lpck->fccType = (FOURCC)ft[0] | ((FOURCC)ft[1] << 8) | ((FOURCC)ft[2] << 16) | ((FOURCC)ft[3] << 24);
        }
        int match = 1;
        if (uFlags & MMIO_FINDRIFF) match = (id == FOURCC_RIFF && (!want_fcc || lpck->fccType == want_fcc));
        else if (uFlags & MMIO_FINDLIST) match = (id == FOURCC_LIST && (!want_fcc || lpck->fccType == want_fcc));
        else if (uFlags & MMIO_FINDCHUNK) match = (id == want_id);
        if (match) return 0;
        long skip = (long)lpck->dwDataOffset + (long)((sz + 1U) & ~1U);
        mmio_do_seek(m, skip, SEEK_SET);
    }
}

UINT WINAPI mmioAscend(HMMIO hmmio, LPMMCKINFO lpck, UINT uFlags) {
    (void)uFlags;
    WynMmio *m = mmio_get(hmmio);
    if (!m || !lpck) return MMIOERR_CANNOTOPEN;
    if (lpck->dwFlags & MMIO_DIRTY) {
        long cur = mmio_cur_pos(m);
        long sz = cur - (long)lpck->dwDataOffset;
        if (sz < 0) sz = 0;
        lpck->cksize = (DWORD)sz;
        if (sz & 1) {
            char z = 0;
            (void)mmioWrite(hmmio, &z, 1);
            cur++;
        }
        mmio_do_seek(m, (long)lpck->dwDataOffset - 4, SEEK_SET);
        uint8_t b[4] = {
            (uint8_t)(lpck->cksize & 0xFFU),
            (uint8_t)((lpck->cksize >> 8) & 0xFFU),
            (uint8_t)((lpck->cksize >> 16) & 0xFFU),
            (uint8_t)((lpck->cksize >> 24) & 0xFFU),
        };
        (void)mmioWrite(hmmio, (const char *)b, 4);
        mmio_do_seek(m, cur, SEEK_SET);
        lpck->dwFlags &= ~MMIO_DIRTY;
        return 0;
    }
    long target = (long)lpck->dwDataOffset + (long)((lpck->cksize + 1U) & ~1U);
    mmio_do_seek(m, target, SEEK_SET);
    return 0;
}

UINT WINAPI mmioCreateChunk(HMMIO hmmio, LPMMCKINFO lpck, UINT uFlags) {
    WynMmio *m = mmio_get(hmmio);
    if (!m || !lpck) return MMIOERR_CANNOTOPEN;
    FOURCC id = lpck->ckid;
    if (uFlags & MMIO_CREATERIFF) id = FOURCC_RIFF;
    else if (uFlags & MMIO_CREATELIST) id = FOURCC_LIST;
    long pos = mmio_cur_pos(m);
    uint8_t hdr[8] = {
        (uint8_t)(id & 0xFFU), (uint8_t)((id >> 8) & 0xFFU),
        (uint8_t)((id >> 16) & 0xFFU), (uint8_t)((id >> 24) & 0xFFU),
        (uint8_t)(lpck->cksize & 0xFFU), (uint8_t)((lpck->cksize >> 8) & 0xFFU),
        (uint8_t)((lpck->cksize >> 16) & 0xFFU), (uint8_t)((lpck->cksize >> 24) & 0xFFU),
    };
    if (mmioWrite(hmmio, (const char *)hdr, 8) != 8) return MMIOERR_CANNOTWRITE;
    lpck->ckid = id;
    lpck->dwDataOffset = (DWORD)(pos + 8);
    lpck->dwFlags = MMIO_DIRTY;
    if (id == FOURCC_RIFF || id == FOURCC_LIST) {
        uint8_t ft[4] = {
            (uint8_t)(lpck->fccType & 0xFFU), (uint8_t)((lpck->fccType >> 8) & 0xFFU),
            (uint8_t)((lpck->fccType >> 16) & 0xFFU), (uint8_t)((lpck->fccType >> 24) & 0xFFU),
        };
        if (mmioWrite(hmmio, (const char *)ft, 4) != 4) return MMIOERR_CANNOTWRITE;
    }
    return 0;
}

/* ---- Waveform playback/recording (waveOut* / waveIn*) backed by SDL3 ---- */
typedef struct WynWaveDev {
    int              in_use;
    int              is_in;
    SDL_AudioSpec    spec;
    SDL_AudioStream *stream;
    HWND             cb_hwnd;
    DWORD            bytes_done;
} WynWaveDev;

static WynWaveDev g_wout, g_win;

static int pcm_to_sdl_spec(const WAVEFORMAT *lpFormat, SDL_AudioSpec *spec) {
    if (!lpFormat || lpFormat->wFormatTag != WAVE_FORMAT_PCM) return 0;
    const PCMWAVEFORMAT *pcm = (const PCMWAVEFORMAT *)lpFormat;
    if (pcm->wf.nChannels < 1 || pcm->wf.nChannels > 2 || pcm->wf.nSamplesPerSec == 0) return 0;
    spec->freq = (int)pcm->wf.nSamplesPerSec;
    spec->channels = (int)pcm->wf.nChannels;
    if (pcm->wBitsPerSample == 8) spec->format = SDL_AUDIO_U8;
    else if (pcm->wBitsPerSample == 16) spec->format = SDL_AUDIO_S16LE;
    else return 0;
    return 1;
}

UINT WINAPI waveOutOpen(HWAVEOUT *lphWaveOut, UINT uDeviceID,
                        const WAVEFORMAT *lpFormat, DWORD dwCallback,
                        DWORD dwInstance, DWORD dwFlags) {
    (void)uDeviceID; (void)dwInstance;
    SDL_AudioSpec spec;
    if (!pcm_to_sdl_spec(lpFormat, &spec)) return WAVERR_BADFORMAT;
    if (dwFlags & WAVE_FORMAT_QUERY) return 0;
    if (!ensure_audio()) return MMSYSERR_NODRIVER;
    memset(&g_wout, 0, sizeof(g_wout));
    g_wout.spec = spec;
    g_wout.in_use = 1;
    if ((dwFlags & CALLBACK_TYPEMASK) == CALLBACK_WINDOW) g_wout.cb_hwnd = (HWND)dwCallback;
    g_wout.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (g_wout.stream) SDL_ResumeAudioStreamDevice(g_wout.stream);
    if (lphWaveOut) *lphWaveOut = (HWAVEOUT)1;
    if (g_wout.cb_hwnd) PostMessage(g_wout.cb_hwnd, MM_WOM_OPEN, 1, 0);
    return 0;
}

UINT WINAPI waveOutClose(HWAVEOUT hWaveOut) {
    (void)hWaveOut;
    HWND cb = g_wout.cb_hwnd;
    if (g_wout.stream) { SDL_DestroyAudioStream(g_wout.stream); g_wout.stream = NULL; }
    g_wout.in_use = 0;
    if (cb) PostMessage(cb, MM_WOM_CLOSE, 1, 0);
    return 0;
}

UINT WINAPI waveOutPrepareHeader(HWAVEOUT hWaveOut, LPWAVEHDR lpWaveOutHdr, UINT uSize) {
    (void)hWaveOut; (void)uSize;
    if (!lpWaveOutHdr) return MMSYSERR_INVALPARAM;
    lpWaveOutHdr->dwFlags |= WHDR_PREPARED;
    return 0;
}

UINT WINAPI waveOutUnprepareHeader(HWAVEOUT hWaveOut, LPWAVEHDR lpWaveOutHdr, UINT uSize) {
    (void)hWaveOut; (void)uSize;
    if (!lpWaveOutHdr) return MMSYSERR_INVALPARAM;
    lpWaveOutHdr->dwFlags &= ~WHDR_PREPARED;
    return 0;
}

UINT WINAPI waveOutWrite(HWAVEOUT hWaveOut, LPWAVEHDR lpWaveOutHdr, UINT uSize) {
    (void)hWaveOut; (void)uSize;
    if (!lpWaveOutHdr || !g_wout.in_use) return MMSYSERR_INVALHANDLE;
    if (g_wout.stream && lpWaveOutHdr->lpData && lpWaveOutHdr->dwBufferLength > 0) {
        (void)SDL_PutAudioStreamData(g_wout.stream, lpWaveOutHdr->lpData, (int)lpWaveOutHdr->dwBufferLength);
        (void)SDL_FlushAudioStream(g_wout.stream);
        g_wout.bytes_done += lpWaveOutHdr->dwBufferLength;
    }
    lpWaveOutHdr->dwFlags |= WHDR_DONE;
    if (g_wout.cb_hwnd) PostMessage(g_wout.cb_hwnd, MM_WOM_DONE, 1, (LPARAM)(uintptr_t)lpWaveOutHdr);
    return 0;
}

UINT WINAPI waveOutReset(HWAVEOUT hWaveOut) {
    (void)hWaveOut;
    if (g_wout.stream) SDL_ClearAudioStream(g_wout.stream);
    g_wout.bytes_done = 0;
    return 0;
}

UINT WINAPI waveOutGetPosition(HWAVEOUT hWaveOut, LPMMTIME lpInfo, UINT uSize) {
    (void)hWaveOut; (void)uSize;
    if (!lpInfo) return MMSYSERR_INVALPARAM;
    int fsz = SDL_AUDIO_FRAMESIZE(g_wout.spec);
    if (fsz <= 0) fsz = 1;
    if (lpInfo->wType == TIME_BYTES) lpInfo->u.cb = g_wout.bytes_done;
    else if (lpInfo->wType == TIME_SAMPLES) lpInfo->u.sample = g_wout.bytes_done / (DWORD)fsz;
    else {
        lpInfo->wType = TIME_BYTES;
        lpInfo->u.cb = g_wout.bytes_done;
    }
    return 0;
}

UINT WINAPI waveInOpen(HWAVEIN *lphWaveIn, UINT uDeviceID,
                       const WAVEFORMAT *lpFormat, DWORD dwCallback,
                       DWORD dwInstance, DWORD dwFlags) {
    (void)uDeviceID; (void)dwInstance;
    SDL_AudioSpec spec;
    if (!pcm_to_sdl_spec(lpFormat, &spec)) return WAVERR_BADFORMAT;
    if (dwFlags & WAVE_FORMAT_QUERY) return 0;
    if (!ensure_audio()) return MMSYSERR_NODRIVER;
    memset(&g_win, 0, sizeof(g_win));
    g_win.is_in = 1;
    g_win.spec = spec;
    g_win.in_use = 1;
    if ((dwFlags & CALLBACK_TYPEMASK) == CALLBACK_WINDOW) g_win.cb_hwnd = (HWND)dwCallback;
    g_win.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, NULL, NULL);
    if (lphWaveIn) *lphWaveIn = (HWAVEIN)2;
    if (g_win.cb_hwnd) PostMessage(g_win.cb_hwnd, MM_WIM_OPEN, 2, 0);
    return 0;
}

UINT WINAPI waveInClose(HWAVEIN hWaveIn) {
    (void)hWaveIn;
    HWND cb = g_win.cb_hwnd;
    if (g_win.stream) { SDL_DestroyAudioStream(g_win.stream); g_win.stream = NULL; }
    g_win.in_use = 0;
    if (cb) PostMessage(cb, MM_WIM_CLOSE, 2, 0);
    return 0;
}

UINT WINAPI waveInPrepareHeader(HWAVEIN hWaveIn, LPWAVEHDR lpWaveInHdr, UINT uSize) {
    (void)hWaveIn; (void)uSize;
    if (!lpWaveInHdr) return MMSYSERR_INVALPARAM;
    lpWaveInHdr->dwFlags |= WHDR_PREPARED;
    return 0;
}

UINT WINAPI waveInUnprepareHeader(HWAVEIN hWaveIn, LPWAVEHDR lpWaveInHdr, UINT uSize) {
    (void)hWaveIn; (void)uSize;
    if (!lpWaveInHdr) return MMSYSERR_INVALPARAM;
    lpWaveInHdr->dwFlags &= ~WHDR_PREPARED;
    return 0;
}

UINT WINAPI waveInAddBuffer(HWAVEIN hWaveIn, LPWAVEHDR lpWaveInHdr, UINT uSize) {
    (void)hWaveIn; (void)uSize;
    if (!lpWaveInHdr || !g_win.in_use) return MMSYSERR_INVALHANDLE;
    lpWaveInHdr->dwBytesRecorded = 0;
    if (g_win.stream && lpWaveInHdr->lpData && lpWaveInHdr->dwBufferLength > 0) {
        int got = SDL_GetAudioStreamData(g_win.stream, lpWaveInHdr->lpData, (int)lpWaveInHdr->dwBufferLength);
        if (got > 0) {
            lpWaveInHdr->dwBytesRecorded = (DWORD)got;
            g_win.bytes_done += (DWORD)got;
        }
    }
    return 0;
}

UINT WINAPI waveInStart(HWAVEIN hWaveIn) {
    (void)hWaveIn;
    if (g_win.stream) SDL_ResumeAudioStreamDevice(g_win.stream);
    return 0;
}

UINT WINAPI waveInReset(HWAVEIN hWaveIn) {
    (void)hWaveIn;
    if (g_win.stream) SDL_PauseAudioStreamDevice(g_win.stream);
    return 0;
}

UINT WINAPI waveInGetPosition(HWAVEIN hWaveIn, LPMMTIME lpInfo, UINT uSize) {
    (void)hWaveIn; (void)uSize;
    if (!lpInfo) return MMSYSERR_INVALPARAM;
    lpInfo->wType = TIME_BYTES;
    lpInfo->u.cb = g_win.bytes_done;
    return 0;
}
