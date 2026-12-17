

# Building with Windows

Install the Pi Pico SDK, and the GNU ARM Compiler.

Next, using PowerShell, in the vfo_os folder, type the following to make the build script executable:

```
Unblock-File build.ps1
```

Build the firmware by typing:

```
./build.ps1
```

Note: If you're using a **Pi Pico W** instead of a plain Pi Pico, then please note that it is untested, and may not work. Use the following command to build for Pi Pico W:

```
./build.ps1 wlan Release

```

If all goes well, a .uf2 suffixed file will be created in a **build-pico-Release** folder.

If you ever want to do a full clean rebuild, then delete that folder and retype the above command.

# Flashing the Pi Pico Board

NOTE: For the following steps, the board should be unpowered (other than the power it will receive from the USB cable), i.e. disconnect any DC power plug.

1. Hold down the BOOTSEL button on the Pi Pico (it is the only button on the board) and then attach the USB connection to the PC. 

2. Release the BOOTSEL button. A USB file system should automatically be mounted. It should be called **RPI-RP2**. If you don't see it in your file explorer, then disconnect the USB connection, hold down the BOOTSEL button and reattempt. If you still don't see it, and you have confirmed the board has no other source of power other than the USB cable, then try a different USB cable, or a different USB port on the PC. As a last resort, you could use a different PC to transfer the firmware (if it is a PC issue).

3. Copy or move the .uf2 suffixed firmware file onto the RPI-RP2 drive file system. It should not take longer than about 10 seconds to transfer.

After the transfer is complete, the firmware will immediately run, and, since it is stored in Flash, the board can be disconnected and reconnected whenever, and the firmware will always run.

To redo (for instance, if you made code modifications and then rebuilt the firmware), disconnect the Pi Pico from the PC, again confirm there is no other DC supply attached, and repeat steps 1-3 above.

# Using the USB Serial User Interface

The VFO project can be operated and monitored if desired via the USB connection.

Install (say) PuTTY or MobaXterm.

The firmware contains a simple user menu. You shoud see a serial COM port appear in Device Manager whenever the USB cable is connected. Use your installed serial port terminal software to connect at 115200 baud.

A text-based interface should appear, follow the displayed information to operate the device. If the screen flickers too much when you press any keys, it is likely that the window is too small; enlargen it slightly.

IMPORTANT NOTE: 

The text-based interface makes use of the function keys F1-F4. If you're using a laptop, you may need to hold down a Fn button too (the precise details may vary).


