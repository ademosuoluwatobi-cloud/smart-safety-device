#pragma once
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <cmath>
#include <algorithm>
#include <cstdarg>
using std::size_t; using std::min; using std::max;
template<class T, class L, class H> T constrain(T x,L l,H h){return x<l?l:x>h?h:x;}
inline void tzset_dummy(){}
extern uint32_t fakeMillis;
inline uint32_t millis(){return fakeMillis;}
#define F(x) x
#define SERIAL_8N1 0
#define HIGH 1
#define LOW 0
#define portENTER_CRITICAL(x) ((void)0)
#define portEXIT_CRITICAL(x) ((void)0)
using portMUX_TYPE=int;
#define portMUX_INITIALIZER_UNLOCKED 0
class String {
 std::string s;
 public:
 String(){} String(const char*x):s(x?x:""){} String(const std::string&x):s(x){}
 template<class T,typename std::enable_if<std::is_integral<T>::value,int>::type=0> String(T v):s(std::to_string(v)){}
 String(double v,int digits){char b[64];snprintf(b,sizeof(b),"%.*f",digits,v);s=b;}
 const char*c_str()const{return s.c_str();} unsigned length()const{return s.size();}
 char operator[](size_t i)const{return s[i];}
 String&operator+=(const String&x){s+=x.s;return *this;} String&operator+=(char c){s+=c;return *this;}
 friend String operator+(String a,const String&b){return a+=b;}
 bool operator==(const String&b)const{return s==b.s;} bool operator!=(const String&b)const{return s!=b.s;}
 bool startsWith(const String&b)const{return s.rfind(b.s,0)==0;}
 int indexOf(const String&b)const{auto i=s.find(b.s);return i==std::string::npos?-1:i;}
 int indexOf(char c, size_t from=0)const{auto i=s.find(c,from);return i==std::string::npos?-1:i;}
 int indexOf(const String& b, size_t from)const{auto i=s.find(b.s,from);return i==std::string::npos?-1:i;}
 String substring(size_t i,size_t e)const{return i<s.size()?s.substr(i,e-i):"";}
 long toInt()const{return strtol(s.c_str(),nullptr,10);}
 void remove(size_t i,size_t n){s.erase(i,n);}
 String substring(size_t i)const{return i<s.size()?s.substr(i):"";}
 void trim(){auto a=s.find_first_not_of(" \t\r\n");if(a==std::string::npos){s.clear();return;}s=s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);}
};
inline size_t strlcpy(char*d,const char*s,size_t n){size_t len=strlen(s);if(n){size_t c=std::min(len,n-1);memcpy(d,s,c);d[c]=0;}return len;}
class HardwareSerial {
 public:std::string input,output;HardwareSerial(int=0){} void begin(int,int=0,int=0,int=0){}void setRxBufferSize(int){}void setTxBufferSize(int){}void updateBaudRate(uint32_t){}
 int available(){return input.size();}int read(){char c=input[0];input.erase(0,1);return (unsigned char)c;}
 void print(const String&s){output+=s.c_str();}void println(const char*s){output+=s;output+='\n';}
 void write(int c){output+=(char)c;}void printf(const char*,...){}
};
inline HardwareSerial Serial;
