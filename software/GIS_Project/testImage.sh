#!/bin/bash

./send_command3.py reset

./send_command3.py image moog2.png --scale 2

./send_command3.py return

./send_command3.py characters "Clarus"
./send_command3.py return

./send_command3.py characters " the"

./send_command3.py return

./send_command3.py characters "DogCow"
./send_command3.py return
