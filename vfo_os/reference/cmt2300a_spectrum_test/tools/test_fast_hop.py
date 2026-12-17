import serial
import time

ser = serial.Serial('COM10', 115200, timeout=1.0)
time.sleep(0.1)

def send_cmd(cmd, wait=0.1):
    ser.write((cmd + "\r\n").encode('utf-8'))
    time.sleep(wait)
    out = ""
    while ser.in_waiting > 0:
        out += ser.read(ser.in_waiting).decode('utf-8', errors='replace')
        time.sleep(0.02)
    return out

# 1. Reset chip
send_cmd("reset", wait=0.2)

# 2. Tune base frequency to 433.0 MHz
send_cmd("tune 433.0", wait=0.2)

# 3. Set FH Step (register 0x64) to 10 (25 kHz step)
send_cmd("w 0x64 10", wait=0.05)

# 4. Put in RX
send_cmd("mode rx", wait=0.05)
print("Chip state after mode rx:", send_cmd("r 0x61"))

# 5. Now hop channels 0, 1, 2, 3, 4, 5, 10, 20... while in RX!
print("\n--- Stepping channels in RX ---")
for ch in [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10]:
    send_cmd(f"w 0x63 {ch}", wait=0.01) # Write channel to 0x63
    time.sleep(0.001) # Wait 1 ms
    dbm = send_cmd("r 0x70", wait=0.02)
    code = send_cmd("r 0x6F", wait=0.02)
    sta = send_cmd("r 0x61", wait=0.02)
    
    dbm_val = dbm.split(' = ')[1].split(' ')[0] if ' = ' in dbm else '?'
    code_val = code.split(' = ')[1].split(' ')[0] if ' = ' in code else '?'
    sta_val = sta.split(' = ')[1].split(' ')[0] if ' = ' in sta else '?'
    print(f"Ch {ch:2d} (freq {433.0 + ch*0.025:.3f} MHz): STA={sta_val}, DBM_REG={dbm_val}, CODE={code_val}")

ser.close()
