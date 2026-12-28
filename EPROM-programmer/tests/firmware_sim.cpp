// Execute the real sketch against a small bus/flash/EEPROM model.
#include "Arduino.h"
#include <cassert>
#include <iostream>
#include <vector>
uint8_t PORTA=0,DDRA=0,PORTC=0,PORTD=0,PORTG=0,PORTL=0,SREG=0;
InputRegister PINA;
FakeSerial Serial;
int pins[80]={};
uint64_t ticks=0;
std::vector<uint8_t> memory(1048576,0xff);
enum Model { FLASH, EEPROM } model=FLASH;
int seq=0, writes=0;
bool idMode=false, eepromLoading=false;
uint64_t lastLoad=0;
uint32_t loadPage=0;
uint32_t decodeAddress() {
  uint32_t a=0;
  for(int i=0;i<8;++i) a|=((PORTC>>(7-i))&1)<<i;
  a|=((PORTD>>7)&1)<<8;
  a|=((PORTG>>2)&1)<<9;
  a|=((PORTG>>1)&1)<<10;
  a|=(PORTG&1)<<11;
  for(int i=0;i<8;++i) a|=((PORTL>>(7-i))&1)<<(12+i);
  return a;
}
void busWrite() {
  assert(pins[A1]==HIGH && pins[A4]==LOW && pins[A3]==HIGH && DDRA==0xff);
  uint32_t a=decodeAddress(); uint8_t v=PORTA; ++writes;
  if (model==EEPROM && eepromLoading) {
    assert(ticks-lastLoad<150); assert((a&~63UL)==loadPage);
    memory[a]=v; lastLoad=ticks; return;
  }
  switch(seq) {
    case 0: assert(a==0x5555 && v==0xaa); seq=1; break;
    case 1: assert(a==0x2aaa && v==0x55); seq=2; break;
    case 2:
      assert(a==0x5555);
      if(v==0x90) { idMode=true; seq=0; }
      else if(v==0xf0) { idMode=false; seq=0; }
      else if(v==0xa0) seq=3;
      else if(v==0x80) seq=4;
      else assert(false);
      break;
    case 3:
      if(model==FLASH) memory[a]&=v;
      else { memory[a]=v; eepromLoading=true; lastLoad=ticks; loadPage=a&~63UL; }
      seq=0; break;
    case 4: assert(a==0x5555 && v==0xaa); seq=5; break;
    case 5: assert(a==0x2aaa && v==0x55); seq=6; break;
    case 6: assert(a==0x5555 && v==0x10); std::fill(memory.begin(),memory.end(),0xff); seq=0; break;
  }
}
void digitalWrite(uint8_t p,int v) {
  ticks+=4; int old=pins[p]; pins[p]=v;
  if(p==A2 && old==LOW && v==HIGH && pins[A0]==LOW) busWrite();
}
int digitalRead(uint8_t p) { return pins[p]; }
void pinMode(uint8_t p,int mode) { if(mode==INPUT_PULLUP) pins[p]=HIGH; }
void delayMicroseconds(unsigned int n) { ticks+=n; if(eepromLoading && ticks-lastLoad>=150) eepromLoading=false; }
void delay(unsigned long n) { ticks+=n*1000; }
uint32_t millis() { return ticks/1000; }
uint8_t fakeRead() {
  assert(pins[A2]==HIGH && pins[A0]==LOW && pins[A1]==LOW);
  assert(pins[A4]==LOW && pins[A3]==LOW && DDRA==0);
  uint32_t a=decodeAddress();
  return idMode ? (a==0 ? 0xbf : a==1 ? 0xb7 : 0xff) : memory[a];
}
#include "../MegaEPROM/MegaEPROM.ino"
std::string issue(const std::string &s) {
  char b[400]; strcpy(b,s.c_str()); Serial.out.clear(); command(b); return Serial.out;
}
int main() {
  setup();
  // Every address line, including A19, must map correctly without disturbing other port bits.
  PORTD=0x35; PORTG=0xf8;
  for(uint32_t a=0;a<1048576;++a) { addressBus(a); assert(decodeAddress()==a); }
  assert((PORTD&0x7f)==0x35 && (PORTG&0xf8)==0xf8);
  assert(crc16((const uint8_t*)"123456789",9)==0x29b1);
  assert(issue("ERASE")=="ERR ERASE_ONLY_SST\n"); assert(writes==0);
  assert(issue("CHIP SST39SF040")=="OK\n");
  assert(issue("ERASE")=="ERR ARM_REQUIRED\n"); assert(writes==0);
  pins[A5]=LOW;
  assert(issue("ID")=="ID BF B7\n"); assert(!idMode);
  assert(issue("WRITE 0 00 0000")=="ERR CRC\n");
  uint8_t bytes[128]; for(int i=0;i<128;++i) bytes[i]=(i*37)&255;
  assert(writable()); assert(programBlock(0,bytes,128));
  for(int i=0;i<128;++i) assert(memory[i]==bytes[i]);
  uint8_t ff=255; int before=writes;
  assert(!programBlock(0,&ff,1)); assert(writes==before); // cannot set a flash bit
  assert(issue("ERASE")=="OK\n"); assert(memory[1]==255);
  assert(issue("READ 524287 2")=="ERR RANGE\n");
  assert(issue("CHIP READ 32768")=="OK\n"); before=writes;
  assert(!writable()); assert(writes==before);
  model=EEPROM; assert(issue("CHIP AT28C256")=="OK\n");
  // Cross two page boundaries from an unaligned start and verify neighboring data.
  assert(programBlock(31,bytes,128));
  for(int i=0;i<128;++i) assert(memory[31+i]==bytes[i]);
  assert(memory[30]==255 && memory[159]==255);
  for(int i=0;i<128;++i) bytes[i]=~bytes[i];
  assert(programBlock(31,bytes,128)); // EEPROM changes bits both ways
  pins[A5]=HIGH; before=writes;
  assert(!programBlock(0,bytes,128)); assert(writes==before);
  std::cout<<"Firmware simulation passed: address mapping, CRC, interlocks, flash ID/erase/program, EEPROM pages.\n";
}
