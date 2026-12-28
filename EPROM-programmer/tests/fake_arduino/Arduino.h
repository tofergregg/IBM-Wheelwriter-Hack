#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <sstream>
using std::min;
using __FlashStringHelper = char;
#define F(s) s
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define A0 54
#define A1 55
#define A2 56
#define A3 57
#define A4 58
#define A5 59
#define __AVR_ATmega2560__ 1
extern uint8_t PORTA, DDRA, PORTC, PORTD, PORTG, PORTL, SREG;
uint8_t fakeRead();
struct InputRegister { operator uint8_t() const { return fakeRead(); } };
extern InputRegister PINA;
void digitalWrite(uint8_t,int);
int digitalRead(uint8_t);
void pinMode(uint8_t,int);
void delayMicroseconds(unsigned int);
void delay(unsigned long);
uint32_t millis();
struct FakeSerial {
  std::string out;
  void begin(int) {}
  int available() { return 0; }
  char read() { return 0; }
  void write(char c) { out+=c; }
  void print(const char *s) { out+=s; }
  void print(char c) { out+=c; }
  template<class T> void print(T v) { std::ostringstream s; s<<v; out+=s.str(); }
  void println() { out+='\n'; }
  template<class T> void println(T v) { print(v); println(); }
};
extern FakeSerial Serial;
