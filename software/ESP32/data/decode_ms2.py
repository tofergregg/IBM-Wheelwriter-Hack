#!/usr/bin/env python3

import sys
class pinVal():
    def __init__(self, micros_time, val):
        self.micros_time = micros_time
        self.val = val

    def __str__(self):
        return f"({self.micros_time}, {self.val})"
    
    def __repr__(self):
        return f"({self.micros_time}, {self.val})"

def main():
    if len(sys.argv) != 2:
        print(f"Usage:\n\t{sys.argv[0]} file.csv")
        quit()

    with open(sys.argv[1]) as f:
        raw_data = f.readlines()

    if ',' in raw_data[0]:
        raw_data = [x[:-1].split(',') for x in raw_data]
    else:
        raw_data = [x[:-1].split(' ') for x in raw_data]
    raw_data = [[int(x[0]),int(x[1])] for x in raw_data]

    data = []
    for t,v in raw_data:
        data.append(pinVal(t,v))

    # if the level has been high and then we get a high-to-low edge,
    # we will expect 10 bits of data, which will take aproximately 53.4 us
    # the first low we get starts a cycle

    time_step = 5.34 # microseconds
    last2 = [0, 0]
    while len(data) > 0:
        d_index = 0
        current_level = data[0].val # should always be 0 as start bit (maybe not...)
        # assert current_level == 0
        
        current_time = data[0].micros_time
        all_bits = [current_level]
        for i in range(9): # get the next nine bits
            current_time += time_step
            try:
                if d_index < len(data) and abs(data[d_index + 1].micros_time - current_time) < 4:
                    # we've reached the next time step
                    d_index += 1
                    current_level = data[d_index].val
            except IndexError:
                quit()
            all_bits.insert(0, current_level)
        # print(f"{all_bits}")
        all_bits = all_bits[1:-1] # remove start and stop bits
        val = bit_list_to_val(all_bits) 
        letter_vals = {0x1: 'a', 
                      0x59: 'b',
                      0x05: 'c',
                      0x07: 'd',
                      0x60: 'e',
                      0x0a: 'f',
                      0x5a: 'g',
                      0x08: 'h',
                      0x5d: 'i',
                      0x56: 'j',
                      0x0b: 'k',
                      0x09: 'l',
                      0x04: 'm',
                      0x51: 'x',
                      0x58: 'y',
                      0x54: 'z',
                      0x21: 'start_command',
                      0x03: 'reply',
                      0x00: 'ack',
                      0x0f: 'after_letter',
                      }
        '''
        if val in letter_vals:
            letter = letter_vals[val]
        else:
            letter = ''
        '''
        asciiTrans = [' ', 'a', 'n', 'r', 'm', 'c', 's', 'd', 'h', 'l', 'f', 'k', ',', 'V', '-', 'G',
                'U', 'F', 'B', 'Z', 'H', 'P', ')', 'R', 'L', 'S', 'N', 'C', 'T', 'D', 'E', 'I', 
                'A', 'J', 'O', '(', 'M', '^', 'Y', '^', '/', 'W', '9', 'K', '3', 'X', '1', '2', 
                '0', '5', '4', '6', '8', '7', '*', '$', '#', '%', '^', '+', '^', '@', 'Q', '&', 
                ']', '[', '^', '^', '^', '^', '^', '^', '^', '!', '?', '"', '\'', '=', ':', '_', 
                ';', 'x', 'q', 'v', 'z', 'w', 'j', '.', 'y', 'b', 'g', 'u', 'p', 'i', 't', 'o', 
                'e', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', 
                '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^', '^']
        # print(val)
        try:
            letter = asciiTrans[val]
        except IndexError:
            letter = '~'

        if last2 == [0x21, 0x3] or last2 == [0xc8, 0x3]:
            print(f"{all_bits} ({hex(val)}) {letter}")
        # print(f"{all_bits} ({hex(val)}) {letter}")

        last2 = last2[1:] + [val]
        # import pdb; pdb.set_trace()
        if current_level == 0:
            data = data[d_index + 4:] # skip the rest of this 0, and the next 0 and 1
        else:
            data = data[d_index + 3:] # skip the next 0 and 1

def bit_list_to_val(bin_list):
    val = 0
    for i, v in enumerate(bin_list[::-1]):
        if v == 1:
            val += 2**i
    return val

if __name__ == "__main__":
    main()
