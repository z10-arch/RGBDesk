#pragma once
#include <stdint.h>
// Wire format is little-endian on x86-64. See docs/PROTOCOL.md.
typedef struct { uint32_t type, bytes, x,y,w,h; } Packet;
typedef struct { int32_t type,a,b; char key[32]; } Input;
