#!/usr/bin/env python3

import subprocess
import sys

def send_byte(byte_value):
    # Prepare the printing process to match: | lpr -P Wheelwriter
    try:
        process = subprocess.Popen(
            ['lpr', '-P', 'Wheelwriter'],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE
        )
        
        # Format a helpful text label, insert the raw high-ASCII byte, and end with DOS CRLF
        payload = f"Byte {byte_value:03d}: ".encode('ascii')
        payload += bytes([byte_value])
        payload += b"\r\n"
        
        # Send the payload to the printer and close the stream
        stdout, stderr = process.communicate(input=payload)
        
        if process.returncode == 0:
            print(f"Successfully sent byte {byte_value} to Wheelwriter queue.")
        else:
            print(f"Error from lpr: {stderr.decode('utf-8', errors='ignore')}")
            
    except Exception as e:
        print(f"Execution failed: {e}")

if __name__ == "__main__":
    print("--- IBM Wheelwriter Single-Byte Prober ---")
    while True:
        try:
            user_input = input("Enter a byte number to test (128-255) or 'q' to quit: ")
            if user_input.lower() == 'q':
                break
                
            byte_num = int(user_input)
            if 0 <= byte_num <= 255:
                send_byte(byte_num)
            else:
                print("Please enter a valid byte between 0 and 255.")
        except ValueError:
            print("Invalid input. Please enter a number.")

