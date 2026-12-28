#include "freertos/FreeRTOS.h"
#include <cmath>

struct pinVal {
  uint32_t micros_time;
  uint8_t val;
};

struct pinVal pinValues[2048]; // circular buffer
struct pinVal *currentArray = pinValues;
char captured_letters[1024];
int capture_idx = 0;

int start = 0;
int idx = 0;
bool capturing = false;
uint32_t startTime = 0;
  
void setup() {
  // pinMode(LED_BUILTIN, OUTPUT);
  pinMode(22, INPUT);
  pinMode(21, INPUT);
  Serial.begin(115200); // opens serial port, sets data rate to 9600 bps
  attachInterrupt(22, pinChange, CHANGE);
  for (int i=0; i < 1024; i++) {
    captured_letters[i] = '%';
  }
}

void loop() {
  //int val = digitalRead(22);
  //Serial.println(val);
  if (capturing) {
    // Serial.println(startTime);
    if (micros() - startTime > 15000) {
       int prevStart = start;
       int prevEnd = idx;
       start = idx;
       capturing = false;
       decode(currentArray, prevStart, prevEnd);
     }
     delay(10);
  }
  // digitalWrite(LED_BUILTIN, LOW);
}

void pinChange() {
  currentArray[idx].micros_time = micros();
  currentArray[idx].val = digitalRead(22);

  if (!capturing) {    
    startTime = currentArray[idx].micros_time;
    capturing = true;
  }
  idx = (idx + 1) % 2048; // wrap when necessary
}

int bit_list_to_val(char *bin_list, int len) {
    int val = 0;
    for (int i=0; i < len; i++) {
        if (bin_list[i] == 1) {
            val +=  (1 << i);
        }
    }
    return val;
}

char reverseAsciiTrans[128] = {
    ' ', 'a', 'n', 'r', 'm', 'c', 's', 'd', 'h', 'l', 'f', 'k', ',', 'V', '-', 'G', 
    'U', 'F', 'B', 'Z', 'H', 'P', ')', 'R', 'L', 'S', 'N', 'C', 'T', 'D', 'E', 'I', 
    'A', 'J', 'O', '(', 'M', '^', 'Y', '^', '/', 'W', '9', 'K', '3', 'X', '1', '2', 
    '0', '5', '4', '6', '8', '7', '*', '$', '#', '%', '^', '+', '^', '@', 'Q', '&', 
    ']', '[', '^', '^', '^', '^', '^', '^', '^', '!', '?', '"', '\'', '=', ':', '_', 
    ';', 'x', 'q', 'v', 'z', 'w', 'j', '.', 'y', 'b', 'g', 'u', 'p', 'i', 't', 'o', 
    'e', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', 
    '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^',
};

void decode(pinVal *valueArray, int startIdx, int endIdx) {
    /*for (int i=startIdx; i < endIdx; i++) {
      Serial.print(valueArray[i].micros_time);
      Serial.print(" ");
      Serial.println(valueArray[i].val);
    }
    Serial.println();
    return;*/
    /*Serial.print(startIdx);
    Serial.print(" ");
    Serial.println(endIdx);*/
    double time_step = 5.34; // microseconds
    uint32_t last2[] = {0, 0};

    int data_start = startIdx;
    char all_bits[256]; // should be plenty for one character
    int total_bits_from_array;
    
    if (endIdx > startIdx) {
      total_bits_from_array = endIdx - startIdx; // 10, 15 -> 5
    } else {
      // 2045, 3 -> 2045, 46, 47, 0, 1, 2, 3
      total_bits_from_array = 2048 - (startIdx - endIdx);
    }

    int bits_so_far = 0;
    while (bits_so_far < total_bits_from_array) {
        int d_index = 0;
        char current_level = valueArray[data_start].val;

        double current_time = valueArray[data_start].micros_time;
        int num_bits = 0;
        for (int i = 0; i < 9; i++) {
            current_time += time_step;
            if (d_index != endIdx && 
                    abs(valueArray[(d_index + data_start + 1) % 2048].micros_time - current_time) < 4) { // we've reached the next time step
                d_index += 1;
                current_level = valueArray[(d_index + data_start) % 2048].val;
            }
            all_bits[num_bits] = current_level;
            num_bits++;
        }

        int val = bit_list_to_val(all_bits, num_bits - 1); // ignore last bit
        // cout << "0x" << std::hex << val << endl;

        if ((last2[0] == 0x21 && last2[1] == 0x3) ||
            (last2[0] == 0xc8 && last2[1] == 0x3)) {
              captured_letters[capture_idx++] = reverseAsciiTrans[val];
              
              // Serial.print(reverseAsciiTrans[val]);
              if (reverseAsciiTrans[val] == 'z') {
                for (int i=0; i < capture_idx; i++) {
                  Serial.print(captured_letters[i]);
                }
                Serial.println();
                
                Serial.println();
                Serial.print("startIdx:");
                Serial.print(startIdx);
                Serial.print("endIdx:");
                Serial.println(endIdx);
                for (int i=0; i < endIdx; i++) {
                  Serial.print(valueArray[i].micros_time);
                  Serial.print(" ");
                  Serial.println(valueArray[i].val);
                }
                
            }
        }

        last2[0] = last2[1];
        last2[1] = val;

        if (current_level == 0) {
            data_start = (data_start + d_index + 4) % 2048; // skip the rest of this 0, and the next 0 and 1
            bits_so_far += d_index + 4;
        } else {
            data_start = (data_start + d_index + 3) % 2048; // skip the next 0 and 1
            bits_so_far += d_index + 3;
        }
    }
}
