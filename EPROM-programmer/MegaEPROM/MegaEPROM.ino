/* Mega 2560 parallel memory reader / SST39SF040 flash / AT28C256 EEPROM.
 * Read README.md before wiring. This is a LOGICAL bus, not a universal socket.
 * A 74HCT245 is required between PORTA and the memory data bus.
 */
#include <Arduino.h>
#include <avr/interrupt.h>
#ifndef ENABLE_SD
#define ENABLE_SD 0
#endif
#if ENABLE_SD
#include <SPI.h>
#include <SD.h>
#endif
#if !defined(__AVR_ATmega2560__)
#error This sketch requires an Arduino Mega 2560
#endif
const uint8_t CE = A0, OE = A1, WE = A2, DIR = A3, BEN = A4, ARM = A5;
const uint16_t BLOCK = 128;
enum Chip { READER, SST39SF040, AT28C256 };
Chip chip = READER;
uint32_t capacity = 32768UL;
char line[320];
uint8_t blockData[BLOCK];
uint16_t used = 0;
bool overflowed = false;

void idleBus() {
  digitalWrite(WE, HIGH); digitalWrite(OE, HIGH); digitalWrite(CE, HIGH);
  digitalWrite(BEN, HIGH);
  DDRA = 0; PORTA = 0; // no pull-ups
  digitalWrite(DIR, LOW);
}
uint8_t reverse8(uint8_t x) {
  x = ((x & 0x55) << 1) | ((x >> 1) & 0x55);
  x = ((x & 0x33) << 2) | ((x >> 2) & 0x33);
  return (x << 4) | (x >> 4);
}
void addressBus(uint32_t a) {
  PORTC = reverse8((uint8_t)a); // D30..37 = A0..7
  PORTD = (PORTD & 0x7f) | ((a & 0x100) ? 0x80 : 0); // D38
  PORTG = (PORTG & 0xf8) | ((a >> 7) & 4) | ((a >> 9) & 2) | ((a >> 11) & 1);
  PORTL = reverse8((uint8_t)(a >> 12)); // D42..49 = A12..19
}
uint8_t readByte(uint32_t a) {
  digitalWrite(WE, HIGH); digitalWrite(OE, HIGH); digitalWrite(CE, HIGH);
  digitalWrite(BEN, HIGH); DDRA = 0; PORTA = 0;
  digitalWrite(DIR, LOW); addressBus(a); digitalWrite(BEN, LOW);
  digitalWrite(CE, LOW); digitalWrite(OE, LOW);
  delayMicroseconds(2);
  uint8_t result = PINA;
  digitalWrite(OE, HIGH); digitalWrite(CE, HIGH); digitalWrite(BEN, HIGH);
  return result;
}
// Caller must select a writable device and check ARM before a command sequence.
void writeCycle(uint32_t a, uint8_t value) {
  digitalWrite(OE, HIGH); digitalWrite(CE, HIGH); digitalWrite(WE, HIGH);
  digitalWrite(BEN, HIGH); digitalWrite(DIR, HIGH);
  PORTA = value; DDRA = 0xff; addressBus(a); digitalWrite(BEN, LOW);
  digitalWrite(CE, LOW); delayMicroseconds(1);
  digitalWrite(WE, LOW); delayMicroseconds(1); digitalWrite(WE, HIGH);
  delayMicroseconds(1); digitalWrite(CE, HIGH); digitalWrite(BEN, HIGH);
}
void unlock(uint8_t command) {
  writeCycle(0x5555, 0xaa); writeCycle(0x2aaa, 0x55); writeCycle(0x5555, command);
}
bool armed() { return digitalRead(ARM) == LOW; }
void error(const __FlashStringHelper *msg) { idleBus(); Serial.print(F("ERR ")); Serial.println(msg); }
void ok() { idleBus(); Serial.println(F("OK")); }
void addressError(const __FlashStringHelper *msg, uint32_t a) {
  idleBus(); Serial.print(F("ERR ")); Serial.print(msg); Serial.print(' '); Serial.println(a);
}
bool flashID(uint8_t &maker, uint8_t &device) {
  if (chip != SST39SF040 || !armed()) return false;
  uint8_t saved = SREG; cli(); unlock(0x90); SREG = saved;
  delayMicroseconds(10); maker = readByte(0); device = readByte(1);
  saved = SREG; cli(); unlock(0xf0); SREG = saved;
  delayMicroseconds(10); idleBus();
  return maker == 0xbf && device == 0xb7;
}
bool writable() {
  if (chip == READER) { error(F("READ_ONLY")); return false; }
  if (!armed()) { error(F("ARM_REQUIRED")); return false; }
  if (chip == SST39SF040) {
    uint8_t m, d;
    if (!flashID(m, d)) { error(F("SST_ID_MISMATCH")); return false; }
  }
  return true;
}
// Data polling followed by two full-byte reads avoids completion races.
bool waitReady(uint32_t a, uint8_t value, uint32_t timeoutMs) {
  uint32_t start = millis();
  do {
    if ((readByte(a) & 0x80) == (value & 0x80)) {
      delayMicroseconds(2);
      uint8_t x = readByte(a), y = readByte(a);
      if (x == value && y == value) return true;
    }
  } while (millis() - start < timeoutMs);
  return false;
}
bool blankCheck() {
  for (uint32_t a = 0; a < capacity; ++a)
    if (readByte(a) != 0xff) { addressError(F("NOT_BLANK"), a); return false; }
  return true;
}
bool eraseFlash() {
  if (chip != SST39SF040) { error(F("ERASE_ONLY_SST")); return false; }
  if (!writable()) return false;
  uint8_t saved = SREG; cli(); unlock(0x80); unlock(0x10); SREG = saved;
  if (!waitReady(0, 0xff, 2000)) { error(F("ERASE_TIMEOUT")); return false; }
  return blankCheck();
}
bool programBlock(uint32_t a, const uint8_t *data, uint16_t count) {
  // Preflight the entire block before any flash byte is changed.
  if (chip == SST39SF040) {
    for (uint16_t i = 0; i < count; ++i) {
      uint8_t old = readByte(a + i);
      if ((old & data[i]) != data[i]) { addressError(F("ERASE_REQUIRED"), a+i); return false; }
    }
    for (uint16_t i = 0; i < count; ++i) {
      if (!armed()) { error(F("ARM_REMOVED")); return false; }
      if (readByte(a+i) == data[i]) continue;
      uint8_t saved = SREG; cli(); unlock(0xa0); writeCycle(a+i, data[i]); SREG = saved;
      if (!waitReady(a+i, data[i], 100)) { addressError(F("PROGRAM_TIMEOUT"), a+i); return false; }
    }
  } else if (chip == AT28C256) {
    uint16_t pos = 0;
    while (pos < count) {
      if (!armed()) { error(F("ARM_REMOVED")); return false; }
      uint16_t n = min((uint16_t)(64 - ((a+pos) & 63)), (uint16_t)(count-pos));
      bool different = false;
      for (uint16_t i = 0; i < n; ++i) if (readByte(a+pos+i) != data[pos+i]) different = true;
      if (different) {
        // Keep every byte-load gap under tBLC=150us, and never cross a 64-byte page.
        // AA/55/A0 works with SDP enabled or disabled and leaves SDP enabled.
        uint8_t saved = SREG; cli(); unlock(0xa0);
        for (uint16_t i = 0; i < n; ++i) writeCycle(a+pos+i, data[pos+i]);
        SREG = saved;
        delayMicroseconds(200); // allow page-load window to end before polling
        if (!waitReady(a+pos+n-1, data[pos+n-1], 30)) {
          addressError(F("EEPROM_TIMEOUT"), a+pos+n-1); return false;
        }
      }
      pos += n;
    }
  } else { error(F("READ_ONLY")); return false; }
  for (uint16_t i = 0; i < count; ++i)
    if (readByte(a+i) != data[i]) { addressError(F("VERIFY_FAILED"), a+i); return false; }
  idleBus(); return true;
}
uint16_t crc16(const uint8_t *data, uint16_t n) {
  uint16_t crc = 0xffff;
  for (uint16_t i=0; i<n; ++i) {
    crc ^= (uint16_t)data[i] << 8;
    for (uint8_t bit=0; bit<8; ++bit) crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
  }
  return crc;
}
void hexByte(uint8_t v) { const char *h="0123456789ABCDEF"; Serial.write(h[v>>4]); Serial.write(h[v&15]); }
bool number(const char *s, uint32_t &v, uint8_t base=10) {
  if (!s || !*s) return false;
  v=0;
  for (; *s; ++s) {
    int d = *s>='0' && *s<='9' ? *s-'0' : *s>='A' && *s<='F' ? *s-'A'+10 : *s>='a' && *s<='f' ? *s-'a'+10 : -1;
    if (d<0 || d>=base || v>(0xffffffffUL-d)/base) return false;
    v=v*base+d;
  }
  return true;
}
bool range(uint32_t a, uint32_t n) { return n>0 && n<=BLOCK && a<capacity && n<=capacity-a; }
#if ENABLE_SD
bool filenameOK(const char *s) {
  if (!s || !*s || strlen(s)>12) return false;
  // Single root-directory 8.3 filename, no paths or special entries.
  uint8_t stem=0, ext=0; bool dot=false;
  for (; *s; ++s) {
    if (*s=='.' && !dot && stem) { dot=true; continue; }
    if (!isalnum(*s) && *s!='_') return false;
    if (dot) { if (++ext>3) return false; } else if (++stem>8) return false;
  }
  return stem && (!dot || ext);
}
void sdOperation(bool programming, const char *name) {
  if (!filenameOK(name)) { error(F("BAD_FILENAME")); return; }
  if (!SD.begin(53)) { error(F("SD_INIT")); return; }
  if (!programming && SD.exists(name)) { error(F("FILE_EXISTS")); return; }
  File f = SD.open(name, programming ? FILE_READ : FILE_WRITE);
  if (!f) { error(F("SD_OPEN")); return; }
  if (programming) {
    if (f.size()!=capacity) { f.close(); error(F("FILE_SIZE")); return; }
    if (!writable()) { f.close(); return; }
    if (chip==SST39SF040 && !blankCheck()) { f.close(); return; }
  }
  for (uint32_t a=0; a<capacity; a+=BLOCK) {
    uint16_t n = min((uint32_t)BLOCK, capacity-a);
    if (programming) {
      if (f.read(blockData,n)!=n) { f.close(); error(F("SD_READ")); return; }
      if (!programBlock(a,blockData,n)) { f.close(); return; }
    } else {
      for (uint16_t i=0;i<n;++i) blockData[i]=readByte(a+i);
      if (f.write(blockData,n)!=n) { f.close(); error(F("SD_WRITE_PARTIAL_FILE")); return; }
    }
  }
  f.flush();
  if (f.getWriteError()) { f.close(); error(F("SD_FLUSH")); return; }
  // Verify the complete saved/programmed image against the device.
  f.close(); f=SD.open(name,FILE_READ);
  if (!f || f.size()!=capacity) { f.close(); error(F("SD_REOPEN")); return; }
  for (uint32_t a=0; a<capacity; ++a) {
    int v=f.read();
    if (v<0 || v!=readByte(a)) { f.close(); addressError(F("SD_VERIFY"),a); return; }
  }
  f.close(); ok();
}
#endif
void command(char *s) {
  char *ctx; char *cmd=strtok_r(s," ",&ctx);
  char *x=strtok_r(NULL," ",&ctx), *y=strtok_r(NULL," ",&ctx), *z=strtok_r(NULL," ",&ctx);
  char *extra=strtok_r(NULL," ",&ctx);
  if (!cmd) return;
  if (extra) { error(F("ARGUMENTS")); return; }
  if (!strcmp(cmd,"PING") && !x) { Serial.println(F("MEGAEPROM 1")); return; }
  if (!strcmp(cmd,"CHIP") && x && !z) {
    if (!strcmp(x,"READ") && y) {
      uint32_t n;
      if (!number(y,n) || !n || n>1048576UL) { error(F("SIZE")); return; }
      chip=READER; capacity=n;
    } else if (!strcmp(x,"SST39SF040") && !y) { chip=SST39SF040; capacity=524288UL; }
    else if (!strcmp(x,"AT28C256") && !y) { chip=AT28C256; capacity=32768UL; }
    else { error(F("CHIP")); return; }
    ok(); return;
  }
  if (!strcmp(cmd,"READ") && x && y && !z) {
    uint32_t a,n;
    if (!number(x,a) || !number(y,n) || !range(a,n)) { error(F("RANGE")); return; }
    for (uint16_t i=0;i<n;++i) blockData[i]=readByte(a+i);
    idleBus(); Serial.print(F("DATA "));
    for (uint16_t i=0;i<n;++i) hexByte(blockData[i]);
    Serial.print(' '); uint16_t c=crc16(blockData,n); hexByte(c>>8); hexByte(c); Serial.println(); return;
  }
  if (!strcmp(cmd,"BLANK") && !x) { if (blankCheck()) ok(); return; }
  if (!strcmp(cmd,"ID") && !x) {
    if (chip!=SST39SF040 || !armed()) { error(F("SELECT_SST_AND_ARM")); return; }
    uint8_t m,d; flashID(m,d); Serial.print(F("ID ")); hexByte(m); Serial.print(' '); hexByte(d); Serial.println(); return;
  }
  if (!strcmp(cmd,"ERASE") && !x) { if (eraseFlash()) ok(); return; }
  if (!strcmp(cmd,"WRITE") && x && y && z) {
    uint32_t a,c; uint16_t len=strlen(y);
    if (!number(x,a) || !len || len%2 || !range(a,len/2) || strlen(z)!=4 || !number(z,c,16)) { error(F("WRITE_FORMAT")); return; }
    for (uint16_t i=0;i<len/2;++i) {
      char pair[3]={y[2*i],y[2*i+1],0}; uint32_t b;
      if (!number(pair,b,16)) { error(F("HEX")); return; } blockData[i]=b;
    }
    if (crc16(blockData,len/2)!=c) { error(F("CRC")); return; }
    if (writable() && programBlock(a,blockData,len/2)) ok(); return;
  }
  if (!strcmp(cmd,"SDCHECK") && x && !y) {
#if ENABLE_SD
    if (!filenameOK(x) || !SD.begin(53)) { error(F("SD_INIT_OR_NAME")); return; }
    File f=SD.open(x,FILE_READ);
    if (!f || f.size()!=capacity) { f.close(); error(F("FILE_SIZE_OR_OPEN")); return; }
    // Read the complete file before authorizing a subsequent erase.
    for (uint32_t a=0;a<capacity;++a) if (f.read()<0) { f.close(); error(F("SD_READ")); return; }
    f.close(); ok();
#else
    error(F("SD_DISABLED"));
#endif
    return;
  }
  if ((!strcmp(cmd,"SDDUMP") || !strcmp(cmd,"SDPROGRAM")) && x && !y) {
#if ENABLE_SD
    sdOperation(!strcmp(cmd,"SDPROGRAM"),x);
#else
    error(F("SD_DISABLED"));
#endif
    return;
  }
  error(F("COMMAND"));
}
void setup() {
  // External pull-ups on /CE, /OE, /WE and /245OE must hold these high at reset.
  for (uint8_t p=A0;p<=A4;++p) { digitalWrite(p,HIGH); pinMode(p,OUTPUT); }
  pinMode(ARM,INPUT_PULLUP); idleBus();
  for (uint8_t p=30;p<=49;++p) { digitalWrite(p,LOW); pinMode(p,OUTPUT); }
  pinMode(53,OUTPUT); digitalWrite(53,HIGH);
  Serial.begin(115200); delay(10); Serial.println(F("MEGAEPROM 1"));
}
void loop() {
  while (Serial.available()) {
    char ch=Serial.read();
    if (ch=='\r') continue;
    if (ch=='\n') {
      if (overflowed) error(F("LINE_TOO_LONG"));
      else { line[used]=0; command(line); }
      used=0; overflowed=false;
    } else if (!overflowed) {
      if (used<sizeof(line)-1) line[used++]=ch; else overflowed=true;
    }
  }
}
