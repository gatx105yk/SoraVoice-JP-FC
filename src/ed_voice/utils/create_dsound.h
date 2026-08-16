#ifndef __UTILS_CREATE_DSOUND_H__
#define __UTILS_CREATE_DSOUND_H__

namespace utils {
// Supply the game's own IDirectSound device (captured by the DSOUND proxy). When set,
// CreateDSound8 reuses it instead of creating a second device. Must be called before StartUp.
void SetGameDSound(void* pGameDS);
void* CreateDSound8(void* hwnd);
// Create a permanent silent looping buffer and start it, so our device keeps a live output
// stream open at all times. On XP + HDMI, opening a new output stream (when a voice starts)
// makes the digital link re-sync and briefly cuts the game's BGM; keeping the stream always
// alive avoids that. The buffer is intentionally never released (lives for the process).
void StartKeepAliveBuffer(void* pDS8);
}  // utils

#endif  // __UTILS_CREATE_DSOUND_H__
