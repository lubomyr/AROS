#ifndef AHI_Drivers_Android_bridge_android_audio_h
#define AHI_Drivers_Android_bridge_android_audio_h

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#include <exec/types.h>

/*
 * AROS runs in its own process, which has no access to Android services. Sound data is
 * sent to the application (AudioServer.java) via a pipe. It consists of packets, every
 * one has this header, followed by 16-bit stereo samples. Zero rate means that the
 * playback is over, there's no data in this packet.
 */
struct AndroidAudioPacket {
    ULONG rate;         /* Sampling frequency in Hz     */
    ULONG length;       /* Length of the data in bytes  */
};

BOOL ANDROIDA_Init(void);
VOID ANDROIDA_Cleanup(void);

/* Never blocks. Returns number of bytes written, which can be less than requested, or -1. */
LONG ANDROIDA_Write(APTR buffer, ULONG size);

/* Returns number of bytes in the pipe that the application hasn't read yet, or -1. */
LONG ANDROIDA_Pending(void);

#endif
