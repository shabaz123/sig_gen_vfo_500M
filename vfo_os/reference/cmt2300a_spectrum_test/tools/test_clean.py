import serial
import time

ser = serial.Serial('COM10', 115200, timeout=2.0)
time.sleep(0.1)

def run_cmd(cmd):
    ser.reset_input_buffer()
    ser.write((cmd + "\r\n").encode('utf-8'))
    # Read until 'spec> ' prompt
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

print("Resetting...")
print(run_cmd("reset"))

print("Tuning to 433.92 MHz...")
print(run_cmd("tune 433.92"))

print("Reading registers 0x61, 0x6F, 0x70:")
print(run_cmd("r 0x61"))
print(run_cmd("r 0x6F"))
print(run_cmd("r 0x70"))
print(run_cmd("rssi"))

ser.close()
