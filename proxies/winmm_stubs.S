.text
.globl stub_winmm_mciExecute
stub_winmm_mciExecute:
    jmp *p_winmm_mciExecute(%rip)
.globl stub_winmm_CloseDriver
stub_winmm_CloseDriver:
    jmp *p_winmm_CloseDriver(%rip)
.globl stub_winmm_DefDriverProc
stub_winmm_DefDriverProc:
    jmp *p_winmm_DefDriverProc(%rip)
.globl stub_winmm_DriverCallback
stub_winmm_DriverCallback:
    jmp *p_winmm_DriverCallback(%rip)
.globl stub_winmm_DrvGetModuleHandle
stub_winmm_DrvGetModuleHandle:
    jmp *p_winmm_DrvGetModuleHandle(%rip)
.globl stub_winmm_GetDriverModuleHandle
stub_winmm_GetDriverModuleHandle:
    jmp *p_winmm_GetDriverModuleHandle(%rip)
.globl stub_winmm_OpenDriver
stub_winmm_OpenDriver:
    jmp *p_winmm_OpenDriver(%rip)
.globl stub_winmm_PlaySound
stub_winmm_PlaySound:
    jmp *p_winmm_PlaySound(%rip)
.globl stub_winmm_PlaySoundA
stub_winmm_PlaySoundA:
    jmp *p_winmm_PlaySoundA(%rip)
.globl stub_winmm_PlaySoundW
stub_winmm_PlaySoundW:
    jmp *p_winmm_PlaySoundW(%rip)
.globl stub_winmm_SendDriverMessage
stub_winmm_SendDriverMessage:
    jmp *p_winmm_SendDriverMessage(%rip)
.globl stub_winmm_WOWAppExit
stub_winmm_WOWAppExit:
    jmp *p_winmm_WOWAppExit(%rip)
.globl stub_winmm_auxGetDevCapsA
stub_winmm_auxGetDevCapsA:
    jmp *p_winmm_auxGetDevCapsA(%rip)
.globl stub_winmm_auxGetDevCapsW
stub_winmm_auxGetDevCapsW:
    jmp *p_winmm_auxGetDevCapsW(%rip)
.globl stub_winmm_auxGetNumDevs
stub_winmm_auxGetNumDevs:
    jmp *p_winmm_auxGetNumDevs(%rip)
.globl stub_winmm_auxGetVolume
stub_winmm_auxGetVolume:
    jmp *p_winmm_auxGetVolume(%rip)
.globl stub_winmm_auxOutMessage
stub_winmm_auxOutMessage:
    jmp *p_winmm_auxOutMessage(%rip)
.globl stub_winmm_auxSetVolume
stub_winmm_auxSetVolume:
    jmp *p_winmm_auxSetVolume(%rip)
.globl stub_winmm_joyConfigChanged
stub_winmm_joyConfigChanged:
    jmp *p_winmm_joyConfigChanged(%rip)
.globl stub_winmm_joyGetDevCapsA
stub_winmm_joyGetDevCapsA:
    jmp *p_winmm_joyGetDevCapsA(%rip)
.globl stub_winmm_joyGetDevCapsW
stub_winmm_joyGetDevCapsW:
    jmp *p_winmm_joyGetDevCapsW(%rip)
.globl stub_winmm_joyGetNumDevs
stub_winmm_joyGetNumDevs:
    jmp *p_winmm_joyGetNumDevs(%rip)
.globl stub_winmm_joyGetPos
stub_winmm_joyGetPos:
    jmp *p_winmm_joyGetPos(%rip)
.globl stub_winmm_joyGetPosEx
stub_winmm_joyGetPosEx:
    jmp *p_winmm_joyGetPosEx(%rip)
.globl stub_winmm_joyGetThreshold
stub_winmm_joyGetThreshold:
    jmp *p_winmm_joyGetThreshold(%rip)
.globl stub_winmm_joyReleaseCapture
stub_winmm_joyReleaseCapture:
    jmp *p_winmm_joyReleaseCapture(%rip)
.globl stub_winmm_joySetCapture
stub_winmm_joySetCapture:
    jmp *p_winmm_joySetCapture(%rip)
.globl stub_winmm_joySetThreshold
stub_winmm_joySetThreshold:
    jmp *p_winmm_joySetThreshold(%rip)
.globl stub_winmm_mciDriverNotify
stub_winmm_mciDriverNotify:
    jmp *p_winmm_mciDriverNotify(%rip)
.globl stub_winmm_mciDriverYield
stub_winmm_mciDriverYield:
    jmp *p_winmm_mciDriverYield(%rip)
.globl stub_winmm_mciFreeCommandResource
stub_winmm_mciFreeCommandResource:
    jmp *p_winmm_mciFreeCommandResource(%rip)
.globl stub_winmm_mciGetCreatorTask
stub_winmm_mciGetCreatorTask:
    jmp *p_winmm_mciGetCreatorTask(%rip)
.globl stub_winmm_mciGetDeviceIDA
stub_winmm_mciGetDeviceIDA:
    jmp *p_winmm_mciGetDeviceIDA(%rip)
.globl stub_winmm_mciGetDeviceIDFromElementIDA
stub_winmm_mciGetDeviceIDFromElementIDA:
    jmp *p_winmm_mciGetDeviceIDFromElementIDA(%rip)
.globl stub_winmm_mciGetDeviceIDFromElementIDW
stub_winmm_mciGetDeviceIDFromElementIDW:
    jmp *p_winmm_mciGetDeviceIDFromElementIDW(%rip)
.globl stub_winmm_mciGetDeviceIDW
stub_winmm_mciGetDeviceIDW:
    jmp *p_winmm_mciGetDeviceIDW(%rip)
.globl stub_winmm_mciGetDriverData
stub_winmm_mciGetDriverData:
    jmp *p_winmm_mciGetDriverData(%rip)
.globl stub_winmm_mciGetErrorStringA
stub_winmm_mciGetErrorStringA:
    jmp *p_winmm_mciGetErrorStringA(%rip)
.globl stub_winmm_mciGetErrorStringW
stub_winmm_mciGetErrorStringW:
    jmp *p_winmm_mciGetErrorStringW(%rip)
.globl stub_winmm_mciGetYieldProc
stub_winmm_mciGetYieldProc:
    jmp *p_winmm_mciGetYieldProc(%rip)
.globl stub_winmm_mciLoadCommandResource
stub_winmm_mciLoadCommandResource:
    jmp *p_winmm_mciLoadCommandResource(%rip)
.globl stub_winmm_mciSendCommandA
stub_winmm_mciSendCommandA:
    jmp *p_winmm_mciSendCommandA(%rip)
.globl stub_winmm_mciSendCommandW
stub_winmm_mciSendCommandW:
    jmp *p_winmm_mciSendCommandW(%rip)
.globl stub_winmm_mciSendStringA
stub_winmm_mciSendStringA:
    jmp *p_winmm_mciSendStringA(%rip)
.globl stub_winmm_mciSendStringW
stub_winmm_mciSendStringW:
    jmp *p_winmm_mciSendStringW(%rip)
.globl stub_winmm_mciSetDriverData
stub_winmm_mciSetDriverData:
    jmp *p_winmm_mciSetDriverData(%rip)
.globl stub_winmm_mciSetYieldProc
stub_winmm_mciSetYieldProc:
    jmp *p_winmm_mciSetYieldProc(%rip)
.globl stub_winmm_midiConnect
stub_winmm_midiConnect:
    jmp *p_winmm_midiConnect(%rip)
.globl stub_winmm_midiDisconnect
stub_winmm_midiDisconnect:
    jmp *p_winmm_midiDisconnect(%rip)
.globl stub_winmm_midiInAddBuffer
stub_winmm_midiInAddBuffer:
    jmp *p_winmm_midiInAddBuffer(%rip)
.globl stub_winmm_midiInClose
stub_winmm_midiInClose:
    jmp *p_winmm_midiInClose(%rip)
.globl stub_winmm_midiInGetDevCapsA
stub_winmm_midiInGetDevCapsA:
    jmp *p_winmm_midiInGetDevCapsA(%rip)
.globl stub_winmm_midiInGetDevCapsW
stub_winmm_midiInGetDevCapsW:
    jmp *p_winmm_midiInGetDevCapsW(%rip)
.globl stub_winmm_midiInGetErrorTextA
stub_winmm_midiInGetErrorTextA:
    jmp *p_winmm_midiInGetErrorTextA(%rip)
.globl stub_winmm_midiInGetErrorTextW
stub_winmm_midiInGetErrorTextW:
    jmp *p_winmm_midiInGetErrorTextW(%rip)
.globl stub_winmm_midiInGetID
stub_winmm_midiInGetID:
    jmp *p_winmm_midiInGetID(%rip)
.globl stub_winmm_midiInGetNumDevs
stub_winmm_midiInGetNumDevs:
    jmp *p_winmm_midiInGetNumDevs(%rip)
.globl stub_winmm_midiInMessage
stub_winmm_midiInMessage:
    jmp *p_winmm_midiInMessage(%rip)
.globl stub_winmm_midiInOpen
stub_winmm_midiInOpen:
    jmp *p_winmm_midiInOpen(%rip)
.globl stub_winmm_midiInPrepareHeader
stub_winmm_midiInPrepareHeader:
    jmp *p_winmm_midiInPrepareHeader(%rip)
.globl stub_winmm_midiInReset
stub_winmm_midiInReset:
    jmp *p_winmm_midiInReset(%rip)
.globl stub_winmm_midiInStart
stub_winmm_midiInStart:
    jmp *p_winmm_midiInStart(%rip)
.globl stub_winmm_midiInStop
stub_winmm_midiInStop:
    jmp *p_winmm_midiInStop(%rip)
.globl stub_winmm_midiInUnprepareHeader
stub_winmm_midiInUnprepareHeader:
    jmp *p_winmm_midiInUnprepareHeader(%rip)
.globl stub_winmm_midiOutCacheDrumPatches
stub_winmm_midiOutCacheDrumPatches:
    jmp *p_winmm_midiOutCacheDrumPatches(%rip)
.globl stub_winmm_midiOutCachePatches
stub_winmm_midiOutCachePatches:
    jmp *p_winmm_midiOutCachePatches(%rip)
.globl stub_winmm_midiOutClose
stub_winmm_midiOutClose:
    jmp *p_winmm_midiOutClose(%rip)
.globl stub_winmm_midiOutGetDevCapsA
stub_winmm_midiOutGetDevCapsA:
    jmp *p_winmm_midiOutGetDevCapsA(%rip)
.globl stub_winmm_midiOutGetDevCapsW
stub_winmm_midiOutGetDevCapsW:
    jmp *p_winmm_midiOutGetDevCapsW(%rip)
.globl stub_winmm_midiOutGetErrorTextA
stub_winmm_midiOutGetErrorTextA:
    jmp *p_winmm_midiOutGetErrorTextA(%rip)
.globl stub_winmm_midiOutGetErrorTextW
stub_winmm_midiOutGetErrorTextW:
    jmp *p_winmm_midiOutGetErrorTextW(%rip)
.globl stub_winmm_midiOutGetID
stub_winmm_midiOutGetID:
    jmp *p_winmm_midiOutGetID(%rip)
.globl stub_winmm_midiOutGetNumDevs
stub_winmm_midiOutGetNumDevs:
    jmp *p_winmm_midiOutGetNumDevs(%rip)
.globl stub_winmm_midiOutGetVolume
stub_winmm_midiOutGetVolume:
    jmp *p_winmm_midiOutGetVolume(%rip)
.globl stub_winmm_midiOutLongMsg
stub_winmm_midiOutLongMsg:
    jmp *p_winmm_midiOutLongMsg(%rip)
.globl stub_winmm_midiOutMessage
stub_winmm_midiOutMessage:
    jmp *p_winmm_midiOutMessage(%rip)
.globl stub_winmm_midiOutOpen
stub_winmm_midiOutOpen:
    jmp *p_winmm_midiOutOpen(%rip)
.globl stub_winmm_midiOutPrepareHeader
stub_winmm_midiOutPrepareHeader:
    jmp *p_winmm_midiOutPrepareHeader(%rip)
.globl stub_winmm_midiOutReset
stub_winmm_midiOutReset:
    jmp *p_winmm_midiOutReset(%rip)
.globl stub_winmm_midiOutSetVolume
stub_winmm_midiOutSetVolume:
    jmp *p_winmm_midiOutSetVolume(%rip)
.globl stub_winmm_midiOutShortMsg
stub_winmm_midiOutShortMsg:
    jmp *p_winmm_midiOutShortMsg(%rip)
.globl stub_winmm_midiOutUnprepareHeader
stub_winmm_midiOutUnprepareHeader:
    jmp *p_winmm_midiOutUnprepareHeader(%rip)
.globl stub_winmm_midiStreamClose
stub_winmm_midiStreamClose:
    jmp *p_winmm_midiStreamClose(%rip)
.globl stub_winmm_midiStreamOpen
stub_winmm_midiStreamOpen:
    jmp *p_winmm_midiStreamOpen(%rip)
.globl stub_winmm_midiStreamOut
stub_winmm_midiStreamOut:
    jmp *p_winmm_midiStreamOut(%rip)
.globl stub_winmm_midiStreamPause
stub_winmm_midiStreamPause:
    jmp *p_winmm_midiStreamPause(%rip)
.globl stub_winmm_midiStreamPosition
stub_winmm_midiStreamPosition:
    jmp *p_winmm_midiStreamPosition(%rip)
.globl stub_winmm_midiStreamProperty
stub_winmm_midiStreamProperty:
    jmp *p_winmm_midiStreamProperty(%rip)
.globl stub_winmm_midiStreamRestart
stub_winmm_midiStreamRestart:
    jmp *p_winmm_midiStreamRestart(%rip)
.globl stub_winmm_midiStreamStop
stub_winmm_midiStreamStop:
    jmp *p_winmm_midiStreamStop(%rip)
.globl stub_winmm_mixerClose
stub_winmm_mixerClose:
    jmp *p_winmm_mixerClose(%rip)
.globl stub_winmm_mixerGetControlDetailsA
stub_winmm_mixerGetControlDetailsA:
    jmp *p_winmm_mixerGetControlDetailsA(%rip)
.globl stub_winmm_mixerGetControlDetailsW
stub_winmm_mixerGetControlDetailsW:
    jmp *p_winmm_mixerGetControlDetailsW(%rip)
.globl stub_winmm_mixerGetDevCapsA
stub_winmm_mixerGetDevCapsA:
    jmp *p_winmm_mixerGetDevCapsA(%rip)
.globl stub_winmm_mixerGetDevCapsW
stub_winmm_mixerGetDevCapsW:
    jmp *p_winmm_mixerGetDevCapsW(%rip)
.globl stub_winmm_mixerGetID
stub_winmm_mixerGetID:
    jmp *p_winmm_mixerGetID(%rip)
.globl stub_winmm_mixerGetLineControlsA
stub_winmm_mixerGetLineControlsA:
    jmp *p_winmm_mixerGetLineControlsA(%rip)
.globl stub_winmm_mixerGetLineControlsW
stub_winmm_mixerGetLineControlsW:
    jmp *p_winmm_mixerGetLineControlsW(%rip)
.globl stub_winmm_mixerGetLineInfoA
stub_winmm_mixerGetLineInfoA:
    jmp *p_winmm_mixerGetLineInfoA(%rip)
.globl stub_winmm_mixerGetLineInfoW
stub_winmm_mixerGetLineInfoW:
    jmp *p_winmm_mixerGetLineInfoW(%rip)
.globl stub_winmm_mixerGetNumDevs
stub_winmm_mixerGetNumDevs:
    jmp *p_winmm_mixerGetNumDevs(%rip)
.globl stub_winmm_mixerMessage
stub_winmm_mixerMessage:
    jmp *p_winmm_mixerMessage(%rip)
.globl stub_winmm_mixerOpen
stub_winmm_mixerOpen:
    jmp *p_winmm_mixerOpen(%rip)
.globl stub_winmm_mixerSetControlDetails
stub_winmm_mixerSetControlDetails:
    jmp *p_winmm_mixerSetControlDetails(%rip)
.globl stub_winmm_mmDrvInstall
stub_winmm_mmDrvInstall:
    jmp *p_winmm_mmDrvInstall(%rip)
.globl stub_winmm_mmGetCurrentTask
stub_winmm_mmGetCurrentTask:
    jmp *p_winmm_mmGetCurrentTask(%rip)
.globl stub_winmm_mmTaskBlock
stub_winmm_mmTaskBlock:
    jmp *p_winmm_mmTaskBlock(%rip)
.globl stub_winmm_mmTaskCreate
stub_winmm_mmTaskCreate:
    jmp *p_winmm_mmTaskCreate(%rip)
.globl stub_winmm_mmTaskSignal
stub_winmm_mmTaskSignal:
    jmp *p_winmm_mmTaskSignal(%rip)
.globl stub_winmm_mmTaskYield
stub_winmm_mmTaskYield:
    jmp *p_winmm_mmTaskYield(%rip)
.globl stub_winmm_mmioAdvance
stub_winmm_mmioAdvance:
    jmp *p_winmm_mmioAdvance(%rip)
.globl stub_winmm_mmioAscend
stub_winmm_mmioAscend:
    jmp *p_winmm_mmioAscend(%rip)
.globl stub_winmm_mmioClose
stub_winmm_mmioClose:
    jmp *p_winmm_mmioClose(%rip)
.globl stub_winmm_mmioCreateChunk
stub_winmm_mmioCreateChunk:
    jmp *p_winmm_mmioCreateChunk(%rip)
.globl stub_winmm_mmioDescend
stub_winmm_mmioDescend:
    jmp *p_winmm_mmioDescend(%rip)
.globl stub_winmm_mmioFlush
stub_winmm_mmioFlush:
    jmp *p_winmm_mmioFlush(%rip)
.globl stub_winmm_mmioGetInfo
stub_winmm_mmioGetInfo:
    jmp *p_winmm_mmioGetInfo(%rip)
.globl stub_winmm_mmioInstallIOProcA
stub_winmm_mmioInstallIOProcA:
    jmp *p_winmm_mmioInstallIOProcA(%rip)
.globl stub_winmm_mmioInstallIOProcW
stub_winmm_mmioInstallIOProcW:
    jmp *p_winmm_mmioInstallIOProcW(%rip)
.globl stub_winmm_mmioOpenA
stub_winmm_mmioOpenA:
    jmp *p_winmm_mmioOpenA(%rip)
.globl stub_winmm_mmioOpenW
stub_winmm_mmioOpenW:
    jmp *p_winmm_mmioOpenW(%rip)
.globl stub_winmm_mmioRead
stub_winmm_mmioRead:
    jmp *p_winmm_mmioRead(%rip)
.globl stub_winmm_mmioRenameA
stub_winmm_mmioRenameA:
    jmp *p_winmm_mmioRenameA(%rip)
.globl stub_winmm_mmioRenameW
stub_winmm_mmioRenameW:
    jmp *p_winmm_mmioRenameW(%rip)
.globl stub_winmm_mmioSeek
stub_winmm_mmioSeek:
    jmp *p_winmm_mmioSeek(%rip)
.globl stub_winmm_mmioSendMessage
stub_winmm_mmioSendMessage:
    jmp *p_winmm_mmioSendMessage(%rip)
.globl stub_winmm_mmioSetBuffer
stub_winmm_mmioSetBuffer:
    jmp *p_winmm_mmioSetBuffer(%rip)
.globl stub_winmm_mmioSetInfo
stub_winmm_mmioSetInfo:
    jmp *p_winmm_mmioSetInfo(%rip)
.globl stub_winmm_mmioStringToFOURCCA
stub_winmm_mmioStringToFOURCCA:
    jmp *p_winmm_mmioStringToFOURCCA(%rip)
.globl stub_winmm_mmioStringToFOURCCW
stub_winmm_mmioStringToFOURCCW:
    jmp *p_winmm_mmioStringToFOURCCW(%rip)
.globl stub_winmm_mmioWrite
stub_winmm_mmioWrite:
    jmp *p_winmm_mmioWrite(%rip)
.globl stub_winmm_mmsystemGetVersion
stub_winmm_mmsystemGetVersion:
    jmp *p_winmm_mmsystemGetVersion(%rip)
.globl stub_winmm_sndPlaySoundA
stub_winmm_sndPlaySoundA:
    jmp *p_winmm_sndPlaySoundA(%rip)
.globl stub_winmm_sndPlaySoundW
stub_winmm_sndPlaySoundW:
    jmp *p_winmm_sndPlaySoundW(%rip)
.globl stub_winmm_timeBeginPeriod
stub_winmm_timeBeginPeriod:
    jmp *p_winmm_timeBeginPeriod(%rip)
.globl stub_winmm_timeEndPeriod
stub_winmm_timeEndPeriod:
    jmp *p_winmm_timeEndPeriod(%rip)
.globl stub_winmm_timeGetDevCaps
stub_winmm_timeGetDevCaps:
    jmp *p_winmm_timeGetDevCaps(%rip)
.globl stub_winmm_timeGetSystemTime
stub_winmm_timeGetSystemTime:
    jmp *p_winmm_timeGetSystemTime(%rip)
.globl stub_winmm_timeGetTime
stub_winmm_timeGetTime:
    jmp *p_winmm_timeGetTime(%rip)
.globl stub_winmm_timeKillEvent
stub_winmm_timeKillEvent:
    jmp *p_winmm_timeKillEvent(%rip)
.globl stub_winmm_timeSetEvent
stub_winmm_timeSetEvent:
    jmp *p_winmm_timeSetEvent(%rip)
.globl stub_winmm_waveInAddBuffer
stub_winmm_waveInAddBuffer:
    jmp *p_winmm_waveInAddBuffer(%rip)
.globl stub_winmm_waveInClose
stub_winmm_waveInClose:
    jmp *p_winmm_waveInClose(%rip)
.globl stub_winmm_waveInGetDevCapsA
stub_winmm_waveInGetDevCapsA:
    jmp *p_winmm_waveInGetDevCapsA(%rip)
.globl stub_winmm_waveInGetDevCapsW
stub_winmm_waveInGetDevCapsW:
    jmp *p_winmm_waveInGetDevCapsW(%rip)
.globl stub_winmm_waveInGetErrorTextA
stub_winmm_waveInGetErrorTextA:
    jmp *p_winmm_waveInGetErrorTextA(%rip)
.globl stub_winmm_waveInGetErrorTextW
stub_winmm_waveInGetErrorTextW:
    jmp *p_winmm_waveInGetErrorTextW(%rip)
.globl stub_winmm_waveInGetID
stub_winmm_waveInGetID:
    jmp *p_winmm_waveInGetID(%rip)
.globl stub_winmm_waveInGetNumDevs
stub_winmm_waveInGetNumDevs:
    jmp *p_winmm_waveInGetNumDevs(%rip)
.globl stub_winmm_waveInGetPosition
stub_winmm_waveInGetPosition:
    jmp *p_winmm_waveInGetPosition(%rip)
.globl stub_winmm_waveInMessage
stub_winmm_waveInMessage:
    jmp *p_winmm_waveInMessage(%rip)
.globl stub_winmm_waveInOpen
stub_winmm_waveInOpen:
    jmp *p_winmm_waveInOpen(%rip)
.globl stub_winmm_waveInPrepareHeader
stub_winmm_waveInPrepareHeader:
    jmp *p_winmm_waveInPrepareHeader(%rip)
.globl stub_winmm_waveInReset
stub_winmm_waveInReset:
    jmp *p_winmm_waveInReset(%rip)
.globl stub_winmm_waveInStart
stub_winmm_waveInStart:
    jmp *p_winmm_waveInStart(%rip)
.globl stub_winmm_waveInStop
stub_winmm_waveInStop:
    jmp *p_winmm_waveInStop(%rip)
.globl stub_winmm_waveInUnprepareHeader
stub_winmm_waveInUnprepareHeader:
    jmp *p_winmm_waveInUnprepareHeader(%rip)
.globl stub_winmm_waveOutBreakLoop
stub_winmm_waveOutBreakLoop:
    jmp *p_winmm_waveOutBreakLoop(%rip)
.globl stub_winmm_waveOutClose
stub_winmm_waveOutClose:
    jmp *p_winmm_waveOutClose(%rip)
.globl stub_winmm_waveOutGetDevCapsA
stub_winmm_waveOutGetDevCapsA:
    jmp *p_winmm_waveOutGetDevCapsA(%rip)
.globl stub_winmm_waveOutGetDevCapsW
stub_winmm_waveOutGetDevCapsW:
    jmp *p_winmm_waveOutGetDevCapsW(%rip)
.globl stub_winmm_waveOutGetErrorTextA
stub_winmm_waveOutGetErrorTextA:
    jmp *p_winmm_waveOutGetErrorTextA(%rip)
.globl stub_winmm_waveOutGetErrorTextW
stub_winmm_waveOutGetErrorTextW:
    jmp *p_winmm_waveOutGetErrorTextW(%rip)
.globl stub_winmm_waveOutGetID
stub_winmm_waveOutGetID:
    jmp *p_winmm_waveOutGetID(%rip)
.globl stub_winmm_waveOutGetNumDevs
stub_winmm_waveOutGetNumDevs:
    jmp *p_winmm_waveOutGetNumDevs(%rip)
.globl stub_winmm_waveOutGetPitch
stub_winmm_waveOutGetPitch:
    jmp *p_winmm_waveOutGetPitch(%rip)
.globl stub_winmm_waveOutGetPlaybackRate
stub_winmm_waveOutGetPlaybackRate:
    jmp *p_winmm_waveOutGetPlaybackRate(%rip)
.globl stub_winmm_waveOutGetPosition
stub_winmm_waveOutGetPosition:
    jmp *p_winmm_waveOutGetPosition(%rip)
.globl stub_winmm_waveOutGetVolume
stub_winmm_waveOutGetVolume:
    jmp *p_winmm_waveOutGetVolume(%rip)
.globl stub_winmm_waveOutMessage
stub_winmm_waveOutMessage:
    jmp *p_winmm_waveOutMessage(%rip)
.globl stub_winmm_waveOutOpen
stub_winmm_waveOutOpen:
    jmp *p_winmm_waveOutOpen(%rip)
.globl stub_winmm_waveOutPause
stub_winmm_waveOutPause:
    jmp *p_winmm_waveOutPause(%rip)
.globl stub_winmm_waveOutPrepareHeader
stub_winmm_waveOutPrepareHeader:
    jmp *p_winmm_waveOutPrepareHeader(%rip)
.globl stub_winmm_waveOutReset
stub_winmm_waveOutReset:
    jmp *p_winmm_waveOutReset(%rip)
.globl stub_winmm_waveOutRestart
stub_winmm_waveOutRestart:
    jmp *p_winmm_waveOutRestart(%rip)
.globl stub_winmm_waveOutSetPitch
stub_winmm_waveOutSetPitch:
    jmp *p_winmm_waveOutSetPitch(%rip)
.globl stub_winmm_waveOutSetPlaybackRate
stub_winmm_waveOutSetPlaybackRate:
    jmp *p_winmm_waveOutSetPlaybackRate(%rip)
.globl stub_winmm_waveOutSetVolume
stub_winmm_waveOutSetVolume:
    jmp *p_winmm_waveOutSetVolume(%rip)
.globl stub_winmm_waveOutUnprepareHeader
stub_winmm_waveOutUnprepareHeader:
    jmp *p_winmm_waveOutUnprepareHeader(%rip)
.globl stub_winmm_waveOutWrite
stub_winmm_waveOutWrite:
    jmp *p_winmm_waveOutWrite(%rip)
