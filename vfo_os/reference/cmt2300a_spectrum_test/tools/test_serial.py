import serial
import time
import sys

def main():
    print("Opening COM10...")
    try:
        ser = serial.Serial('COM10', 115200, timeout=1.0)
    except Exception as e:
        print(f"Error opening port: {e}")
        return

    time.sleep(0.1)
    ser.reset_input_buffer()

    def send_cmd(cmd):
        print(f"\n>>> SEND: {cmd}")
        ser.write((cmd + "\r\n").encode('utf-8'))
        time.sleep(0.15)
        out = ""
        while ser.in_waiting > 0:
            chunk = ser.read(ser.in_waiting).decode('utf-8', errors='replace')
            out += chunk
            time.sleep(0.05)
        print(out)
        return out

    send_cmd("")
    send_cmd("status")
    send_cmd("pause")
    send_cmd("status")
    send_cmd("regs")
    send_cmd("rssi")
    send_cmd("dump all")

    ser.close()

if __name__ == '__main__':
    main()
