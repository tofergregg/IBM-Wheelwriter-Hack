#!/usr/bin/env python3

import sys

def main():
    if len(sys.argv) != 2:
        print(f"Usage:\n\t{sys.argv[0]} file.csv")
        quit()

    with open(sys.argv[1]) as f:
        data = f.readlines()

    # data = [x[:-1].split(',') for x in data]
    data = [x[:-1].split(' ') for x in data]
    data = [[int(x[0]),int(x[1])] for x in data]

    # find all bytes
    while True:
        # assume 5.34us pulses
        # import pdb; pdb.set_trace()
        first_zero = data[0][0]

        # 12-bits
        last_edge = first_zero + 51
        edges = [first_zero]
        for i in range(12):
            edges.append(edges[-1] + 5.34)

        edges = [round(x) for x in edges]
        
        # print(edges)

        byte_data = [x for x in data if x[0] <= last_edge + 3]
        print(f"bd: {byte_data}")
        data = data[len(byte_data):]
        if data[2][0] - data[1][0] > 10000:
            print("Next letter")
        data = data[2:] # ignore next 0 and 1
        if len(data) == 0:
            break

        expanded = []
        i = 1
        for t, val in byte_data[1:]: # ignore start bit
            while True:
                if abs(t - edges[i]) <= 3:
                    # found
                    expanded.insert(0, val)
                    last_val = val
                    i += 1
                    break
                else:
                    # not found
                    expanded.insert(0, last_val)
                    i += 1

        # remove stop bit and first 0
        expanded = expanded[2:]
        expanded_val = to_bin(expanded)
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
                      0x21: 'start_command',
                      0x03: 'reply',
                      0x00: 'ack',
                      0x0f: 'after_letter',
                      }
        if expanded_val in letter_vals:
            letter = letter_vals[expanded_val]
        else:
            letter = ''

        print(f"{expanded} {letter}")
        if letter == 'c':
            import pdb; pdb.set_trace()

def to_bin(lst):
    val = 0
    for i, v in enumerate(lst[::-1]):
        if v == 1:
            val += 2**i
    return val
if __name__ == "__main__":
    main()
