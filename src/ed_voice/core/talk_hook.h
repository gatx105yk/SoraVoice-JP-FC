#ifndef ED_VOICE_CORE_TALK_HOOK_H
#define ED_VOICE_CORE_TALK_HOOK_H

// Hook on the scena VM's opcode dispatch table.
//
// The text hook only fires on '#', so a message that carries no control code
// is invisible to it -- and the message text alone cannot always say which
// take should play. The VM, however, stores the scena slot and the byte
// offset of the current instruction into its context right before dispatching:
//
//   mov  al, [ebp+2]                    ; scena slot
//   sub  cx, [ebx+eax*4+0x428]          ; cx = cursor - scena base
//   mov  [ebp+6], cx                    ; offset within the scena
//   mov  dl, [edi]                      ; opcode
//   call dword ptr [edx*4 + kDispatchTable]
//
// Hooking the talk opcodes therefore gives an exact (scena, offset) for every
// message, with no dependence on the text. The table lives in .data, so this
// costs three pointer writes and no code patching.
namespace talk_hook {

// Called for every message the VM is about to draw, with the voice ids the
// table holds for it: the first is this message's, the rest are its pages.
typedef void (*PlayFn)(const char* vids, int count);
void SetPlayCallback(PlayFn fn);

// Verifies the table looks as expected and redirects the talk opcodes.
// Does nothing when the exe does not match.
void Install();

// Marks a scena to be written out the next time a message is drawn, so the
// bytes the game actually loaded can be compared against the offline rebuild.
void WantDump(const char* name);

// Restores the original handlers.
void Uninstall();

}  // namespace talk_hook

#endif  // ED_VOICE_CORE_TALK_HOOK_H
