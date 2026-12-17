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

# Let's write a loop in Python using 'w' and 'r' to measure exact RSSI timing
# 1. Put in STBY
send_cmd("mode stby")

# 2. Command GO_RX (w 0x60 0x05)
# And immediately read RSSI_DBM (0x70) and RSSI_CODE (0x6F) at different delays
delays = [0.001, 0.002, 0.003, 0.005, 0.010, 0.020, 0.050]
print("Testing RSSI reading vs delay after GO_RX:")
for d in delays:
    send_cmd("mode stby", wait=0.05)
    send_cmd("w 0x60 0x05", wait=0.01) # GO_RX
    time.sleep(d)
    out = send_cmd("r 0x70", wait=0.05)
    code_out = send_cmd("r 0x6F", wait=0.05)
    sta_out = send_cmd("r 0x61", wait=0.05)
    print(f"Delay {d*1000:4.1f} ms -> 0x70: {out.splitlines()[1] if len(out.splitlines())>1 else out} | 0x6F: {code_out.splitlines()[1] if len(code_out.splitlines())>1 else code_out}")

ser.close()
