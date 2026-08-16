#ifndef __ED_VOICE_H__
#define __ED_VOICE_H__

#ifndef EXTERNC
#ifdef __cplusplus
#define EXTERNC extern "C"
#else
#define EXTERNC 
#endif  // __cplusplus
#endif  // !EXTERNC

EXTERNC int __cdecl StartUp();

// Called by the DSOUND proxy (before StartUp) to hand over the game's own IDirectSound
// device, so voice playback can share it instead of creating a second device.
EXTERNC void __cdecl SetGameDSound(void* pGameDS);

#undef EXTERNC

#endif  // __ED_VOICE_H__
