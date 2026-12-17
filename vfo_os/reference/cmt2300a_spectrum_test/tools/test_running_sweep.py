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

print("Resuming continuous sweep...")
print(run_cmd("run"))

time.sleep(1.0) # Let it sweep for a second

print("Status while running:")
print(run_cmd("status"))

ser.close()
