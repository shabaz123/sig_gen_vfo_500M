import serial
import time

ser = serial.Serial('COM10', 115200, timeout=2.0)
time.sleep(0.1)

def run_cmd(cmd):
    ser.reset_input_buffer()
    ser.write((cmd + "\r\n").encode('utf-8'))
    buf = ""
    start = time.time()
    while time.time() - start < 2.0:
        if ser.in_waiting > 0:
            c = ser.read(ser.in_waiting).decode('utf-8', errors='replace')
            buf += c
            if 'spec> ' in buf:
                break
        time.sleep(0.01)
    return buf

print("Setting SYS11 (0x16) to 0x00 (No Filtering)...")
print(run_cmd("w 0x16 0x00"))

print("Tuning to 433.92 MHz...")
print(run_cmd("tune 433.92"))

print("Reading RSSI:")
print(run_cmd("rssi"))

print("Testing rapid RSSI samples (every 5 ms):")
print(run_cmd("rssi 10 5"))

ser.close()
