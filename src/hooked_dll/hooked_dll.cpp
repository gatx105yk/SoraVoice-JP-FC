#include <Windows.h>

#ifdef DINPUT8
#define DLL_NAME dinput8
#define API_NAME DirectInput8Create
#define HOOKED_API Hooked_DirectInput8Create
#define PARAMS_DCL (HINSTANCE hinst, DWORD dwVersion, REFIID riidltf, LPVOID * ppvOut, LPUNKNOWN punkOuter)
#define PARAMS_CALL (hinst, dwVersion, riidltf, ppvOut, punkOuter)
#define ERR_CODE 0x80070057
#elif defined(DSOUND)
#define DLL_NAME dsound
#define API_NAME DirectSoundCreate
#define HOOKED_API Hooked_DirectSoundCreate
#define PARAMS_DCL (LPGUID lpGuid, LPVOID* ppDS, LPUNKNOWN pUnkOuter)
#define PARAMS_CALL (lpGuid, ppDS, pUnkOuter)
#define ERR_CODE 0x88780032
#endif

#define _S(V) #V
#define S(V) _S(V)

#define NAME_OLD_DLL S(DLL_NAME) "_old.dll"
#define SYS_PATH_DLL "%systemroot%\\System32\\" S(DLL_NAME) ".dll"
#define STR_HOOKAPI_NAME S(API_NAME)

#define STR_ED_VOICE_DLL "voice/ed_voice.dll"
#define STR_STARTUP "StartUp"

#define MAX_PATH_LEN 512

typedef HRESULT WINAPI HookedAPIType PARAMS_DCL;
typedef int __cdecl EdVoiceAPIType();

#ifdef __cplusplus
#define EXTERN_C_LINKAGE extern "C"
#else
#define EXTERN_C_LINKAGE
#endif  // __cplusplus

// The real system DLL, shared by the hooked entry point and by the forwarders.
static HMODULE real_dll() {
    static HMODULE dll = NULL;
    if (!dll) {
        dll = LoadLibraryA(NAME_OLD_DLL);
        if (!dll) {
            char buff[MAX_PATH_LEN + 1];
            ExpandEnvironmentStringsA(SYS_PATH_DLL, buff, sizeof(buff));
            dll = LoadLibraryA(buff);
        }
    }
    return dll;
}

static FARPROC real_proc(const char* name) {
    HMODULE dll = real_dll();
    return dll ? GetProcAddress(dll, name) : NULL;
}

EXTERN_C_LINKAGE
HRESULT WINAPI HOOKED_API PARAMS_DCL {
#if _DEBUG
    MessageBox(0, "Pause", "Pause", 0);
#endif  // _DEBUG

    static HookedAPIType* api_ori = NULL;
    static int tried = 0;

    if (!api_ori) {
        api_ori = (HookedAPIType*)real_proc(STR_HOOKAPI_NAME);
    }
    HRESULT rst = api_ori ? api_ori PARAMS_CALL : (HRESULT)ERR_CODE;

    if (!tried) {
        tried = 1;
        HMODULE dll = LoadLibraryA(STR_ED_VOICE_DLL);
        if (dll) {
#ifdef DSOUND
            // Hand the game's own IDirectSound device to ed_voice so voice playback shares it
            // instead of creating a second device (avoids XP BGM drop-out / crackle).
            // GetProcAddress may fail against an older ed_voice.dll; then it simply keeps the
            // legacy behavior of creating its own device.
            typedef void (__cdecl *SetGameDSType)(void*);
            SetGameDSType set_game_ds = (SetGameDSType)GetProcAddress(dll, "SetGameDSound");
            if (set_game_ds) {
                set_game_ds((SUCCEEDED(rst) && ppDS) ? *ppDS : NULL);
            }
#endif  // DSOUND
            EdVoiceAPIType* start_up = (EdVoiceAPIType*)GetProcAddress(dll, STR_STARTUP);
            if (!start_up || !start_up()) {
                FreeLibrary(dll);
            }
        }
    }

    return rst;
}

#ifdef DSOUND

// The proxy used to export DirectSoundCreate and nothing else. Anything else in
// the process that reaches for dsound.dll gets this file instead of the real one,
// because the application directory is searched first -- and that includes code
// injected into the game, such as RTSSHooks.dll doing MSI Afterburner's audio
// capture. Those callers ask for DirectSoundCaptureCreate, find no such export
// and give up, which is why video capture failed while the OSD and the framerate
// limiter (neither of which touches dsound) kept working.
//
// The eleven remaining exports are forwarded to the real DLL. All of them are
// __stdcall returning HRESULT, so only the argument count has to be right for
// the stack to stay balanced; parameters are left untyped so that dsound.h and
// the DirectX SDK are not needed to build this.

typedef HRESULT(WINAPI* Fn2)(void*, void*);
typedef HRESULT(WINAPI* Fn3)(void*, void*, void*);
typedef HRESULT(WINAPI* Fn10)(void*, void*, void*, void*, void*, DWORD, void*, void*, void*, void*);

#define FWD2(name)                                                  \
    EXTERN_C_LINKAGE HRESULT WINAPI Fwd_##name(void* a, void* b) {  \
        static Fn2 p = NULL;                                        \
        if (!p) p = (Fn2)real_proc(#name);                          \
        return p ? p(a, b) : E_FAIL;                                \
    }

#define FWD3(name)                                                           \
    EXTERN_C_LINKAGE HRESULT WINAPI Fwd_##name(void* a, void* b, void* c) {  \
        static Fn3 p = NULL;                                                 \
        if (!p) p = (Fn3)real_proc(#name);                                   \
        return p ? p(a, b, c) : E_FAIL;                                      \
    }

FWD2(DirectSoundEnumerateA)
FWD2(DirectSoundEnumerateW)
FWD3(DllGetClassObject)
FWD3(DirectSoundCaptureCreate)
FWD2(DirectSoundCaptureEnumerateA)
FWD2(DirectSoundCaptureEnumerateW)
FWD2(GetDeviceID)
FWD3(DirectSoundCreate8)
FWD3(DirectSoundCaptureCreate8)

EXTERN_C_LINKAGE
HRESULT WINAPI Fwd_DllCanUnloadNow(void) {
    typedef HRESULT(WINAPI* Fn0)(void);
    static Fn0 p = NULL;
    if (!p) p = (Fn0)real_proc("DllCanUnloadNow");
    // S_FALSE means "keep me loaded", which is the safe answer if the real DLL
    // is unreachable -- unloading a proxy the game still imports would be fatal.
    return p ? p() : S_FALSE;
}

EXTERN_C_LINKAGE
HRESULT WINAPI Fwd_DirectSoundFullDuplexCreate(void* a, void* b, void* c, void* d, void* e,
                                               DWORD level, void* g, void* h, void* i, void* j) {
    static Fn10 p = NULL;
    if (!p) p = (Fn10)real_proc("DirectSoundFullDuplexCreate");
    return p ? p(a, b, c, d, e, level, g, h, i, j) : E_FAIL;
}

#endif  // DSOUND
