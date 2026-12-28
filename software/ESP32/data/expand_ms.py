#!/usr/bin/env python3

import sys

if len(sys.argv) != 2:
    print(f"Usage:\n\t{sys.argv[0]} file.csv")
    quit()

with open(sys.argv[1]) as f:
    data = f.readlines()

data = [x[:-1].split(',') for x in data]
data = [[int(x[0]),int(x[1])] for x in data]

new_values = []
for i, (t, v) in enumerate(data):
    new_values.append([t,v])
    start = t + 1
    try:
        end = data[i+1][0]
    except:
        end = t + 1 + 100
    for j in range(start, end):
        new_values.append([j, v])

for v1, v2 in new_values:
    print(f"{v1}\t{v2}")


