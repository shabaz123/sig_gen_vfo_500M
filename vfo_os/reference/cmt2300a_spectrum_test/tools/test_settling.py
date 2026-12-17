import serial
import time

ser = serial.Serial('COM10', 115200, timeout=1.0)
time.sleep(0.1)

def send_cmd(cmd, wait=0.15):
    ser.write((cmd + "\r\n").encode('utf-8'))
    time.sleep(wait)
    out = ""
    while ser.in_waiting > 0:
        out += ser.read(ser.in_waiting).decode('utf-8', errors='replace')
        time.sleep(0.02)
    return out

# 1. Park at 433.92 MHz
print(send_cmd("tune 433.92", wait=0.3))

# 2. Sample RSSI immediately and over time
print("\n--- Sampling RSSI over 500 ms at 433.92 MHz ---")
print(send_cmd("rssi 10 50", wait=0.8))

# 3. Check what happens if we switch to STBY then RX
print("\n--- Switching STBY -> RX ---")
print(send_cmd("mode stby", wait=0.1))
print(send_cmd("r 0x61", wait=0.1))
print(send_cmd("mode rx", wait=0.1))
print(send_cmd("r 0x61", wait=0.1))
print(send_cmd("rssi 5 20", wait=0.3))

ser.close()
