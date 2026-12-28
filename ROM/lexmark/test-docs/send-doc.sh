#!/bin/bash

sed -e 's/$/\'$'\r/' $1 | lpr -P Wheelwriter
