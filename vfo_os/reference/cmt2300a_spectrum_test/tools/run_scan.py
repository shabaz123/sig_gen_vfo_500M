import serial
import time

ser = serial.Serial('COM10', 115200, timeout=1.0)
time.sleep(0.1)

def send_cmd(cmd, wait=0.2):
    ser.write((cmd + "\r\n").encode('utf-8'))
    time.sleep(wait)
    out = ""
    while ser.in_waiting > 0:
        out += ser.read(ser.in_waiting).decode('utf-8', errors='replace')
        time.sleep(0.05)
    return out

# Let's pause and run a 20-point scan from 428.920 to 438.920
print("Running scan...")
out = send_cmd("scan 428.92 438.92 30", wait=1.5)
print(out)

ser.close()
