.text
.globl stub_dsound_DirectSoundCreate
stub_dsound_DirectSoundCreate:
    jmp *p_dsound_DirectSoundCreate(%rip)
.globl stub_dsound_DirectSoundEnumerateA
stub_dsound_DirectSoundEnumerateA:
    jmp *p_dsound_DirectSoundEnumerateA(%rip)
.globl stub_dsound_DirectSoundEnumerateW
stub_dsound_DirectSoundEnumerateW:
    jmp *p_dsound_DirectSoundEnumerateW(%rip)
.globl stub_dsound_DllCanUnloadNow
stub_dsound_DllCanUnloadNow:
    jmp *p_dsound_DllCanUnloadNow(%rip)
.globl stub_dsound_DllGetClassObject
stub_dsound_DllGetClassObject:
    jmp *p_dsound_DllGetClassObject(%rip)
.globl stub_dsound_DirectSoundCaptureCreate
stub_dsound_DirectSoundCaptureCreate:
    jmp *p_dsound_DirectSoundCaptureCreate(%rip)
.globl stub_dsound_DirectSoundCaptureEnumerateA
stub_dsound_DirectSoundCaptureEnumerateA:
    jmp *p_dsound_DirectSoundCaptureEnumerateA(%rip)
.globl stub_dsound_DirectSoundCaptureEnumerateW
stub_dsound_DirectSoundCaptureEnumerateW:
    jmp *p_dsound_DirectSoundCaptureEnumerateW(%rip)
.globl stub_dsound_GetDeviceID
stub_dsound_GetDeviceID:
    jmp *p_dsound_GetDeviceID(%rip)
.globl stub_dsound_DirectSoundFullDuplexCreate
stub_dsound_DirectSoundFullDuplexCreate:
    jmp *p_dsound_DirectSoundFullDuplexCreate(%rip)
.globl stub_dsound_DirectSoundCreate8
stub_dsound_DirectSoundCreate8:
    jmp *p_dsound_DirectSoundCreate8(%rip)
.globl stub_dsound_DirectSoundCaptureCreate8
stub_dsound_DirectSoundCaptureCreate8:
    jmp *p_dsound_DirectSoundCaptureCreate8(%rip)
