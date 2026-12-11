#pragma once
struct Preferences { size_t putBytes(const char*,const void*,size_t n){return n;} size_t getBytesLength(const char*){return 0;} size_t getBytes(const char*,void*,size_t){return 0;} void putUShort(const char*,uint16_t){} void putUChar(const char*,uint8_t){} };
