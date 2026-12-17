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

print("=== Tuning step-by-step from 428 to 438 MHz ===")
freqs = [428.0, 429.0, 430.0, 431.0, 432.0, 433.0, 434.0, 435.0, 436.0, 437.0, 438.0]
for f in freqs:
    resp = run_cmd(f"tune {f}")
    time.sleep(0.05)
    r70 = run_cmd("r 0x70")
    r6f = run_cmd("r 0x6F")
    r61 = run_cmd("r 0x61")
    
    val70 = r70.split(' = ')[1].split(' ')[0] if ' = ' in r70 else '?'
    val6f = r6f.split(' = ')[1].split(' ')[0] if ' = ' in r6f else '?'
    val61 = r61.split(' = ')[1].split(' ')[0] if ' = ' in r61 else '?'
    
    dbm = int(val70, 16) - 128 if val70 != '?' else 0
    code_dbm = int(val6f, 16)//2 - 128 if val6f != '?' else 0
    print(f"Freq {f:6.2f} MHz: STA={val61} | DBM_REG={val70} ({dbm:4d} dBm) | CODE={val6f} ({code_dbm:4d} dBm)")

ser.close()
