import serial
import time

ser = serial.Serial('COM10', 115200, timeout=10.0)
time.sleep(0.1)

ser.reset_input_buffer()
ser.write(b"scan 428.920 438.920 142\r\n")

lines = []
start = time.time()
while time.time() - start < 10.0:
    line = ser.readline().decode('utf-8', errors='replace').strip()
    if line:
        lines.append(line)
        if "SCAN COMPLETE" in line:
            break

print(f"Received {len(lines)} lines")
vals = []
for l in lines:
    if l.startswith('#') or 'spec>' in l or not l:
        continue
    parts = l.split(',')
    if len(parts) >= 2:
        try:
            f = float(parts[0])
            dbm = int(parts[1])
            vals.append((f, dbm))
        except:
            pass

print(f"Parsed {len(vals)} data points:")
for f, dbm in vals[::10]: # print every 10th
    print(f"  {f:7.3f} MHz: {dbm:4d} dBm")

# Check if there is any square step
diffs = [vals[i][1] - vals[i-1][1] for i in range(1, len(vals))]
max_step = max(abs(d) for d in diffs) if diffs else 0
print(f"Max point-to-point diff: {max_step} dBm")
print(f"Min dBm: {min(v[1] for v in vals)}, Max dBm: {max(v[1] for v in vals)}")

ser.close()
