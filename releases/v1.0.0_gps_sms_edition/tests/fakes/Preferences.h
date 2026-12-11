#pragma once
#include <map>
#include <vector>
#include "Arduino.h"
class Preferences {
 public:bool writesOk=true;std::map<std::string,std::vector<char>> data;
 bool begin(const char*,bool){return true;}
 size_t getBytesLength(const char*k){return data[k].size();}
 size_t getBytes(const char*k,void*p,size_t n){n=std::min(n,data[k].size());memcpy(p,data[k].data(),n);return n;}
 size_t putBytes(const char*k,const void*p,size_t n){if(!writesOk)return 0;data[k]=std::vector<char>((const char*)p,(const char*)p+n);return n;}
};
