

# Building with Linux

For Debian, Ubuntu, Linux Mint and Raspberry Pi OS, the typical development dependencies can be installed using:

```
sudo apt update
sudo apt install git cmake ninja-build build-essential \
    gcc-arm-none-eabi libnewlib-arm-none-eabi \
    libstdc++-arm-none-eabi-newlib libusb-1.0-0-dev \
    pkg-config python3
```

Install the Pi Pico SDK, using:

```
mkdir -p ~/pico
cd ~/pico

git clone --recurse-submodules \
    https://github.com/raspberrypi/pico-sdk.git

export PICO_SDK_PATH="$HOME/pico/pico-sdk"
```

Add the following to your ~/.bashrc file:

```
export PICO_SDK_PATH="$HOME/pico/pico-sdk"
```

In the vfo_os folder, type the following to make the build script executable:

```
chmod +x build.sh
```

Build the firmware by typing:

```
./build.sh
```

Note: If you're using a **Pi Pico W** instead of a plain Pi Pico, then please note that it is untested, and may not work. Use the following command to build for Pi Pico W:

```
./build.sh wlan Release

```

If all goes well, a .uf2 suffixed file will be created in a **build-pico-Release** folder.

If you ever want to do a full clean rebuild, then delete that folder and retype the above command.

# Flashing the Pi Pico Board

NOTE: For the following steps, the board should be unpowered (other than the power it will receive from the USB cable), i.e. disconnect any DC power plug.

1. Hold down the BOOTSEL button on the Pi Pico (it is the only button on the board) and then attach the USB connection to the PC. 

2. Release the BOOTSEL button. A USB file system should automatically be mounted. It should be called **RPI-RP2**. Use a file explorer app and you should see it. If you don't see it, then disconnect the USB connection, hold down the BOOTSEL button and reattempt. If you still don't see it, and you have confirmed the board has no other source of power other than the USB cable, then try a different USB cable, or a different USB port on the PC. As a last resort, you could use a different PC to transfer the firmware (if it is a PC issue).

3. Copy or move the .uf2 suffixed firmware file onto the RPI-RP2 drive file system. It should not take longer than about 10 seconds to transfer.

After the transfer is complete, the firmware will immediately run, and, since it is stored in Flash, the board can be disconnected and reconnected whenever, and the firmware will always run.

To redo (for instance, if you made code modifications and then rebuilt the firmware), disconnect the Pi Pico from the PC, again confirm there is no other DC supply attached, and repeat steps 1-3 above.

# Using the USB Serial User Interface

The VFO project can be operated and monitored if desired via the USB connection.

Install **tio**:

```
sudo apt install tio
```

The firmware contains a simple user menu. You shoud see a /dev/ttyACM0 (or similar) device appear whenever the USB cable is connected. You can use tio to connect:

```
tio /dev/ttyACM0
```

A text-based interface should appear, follow the displayed information to operate the device. If the screen flickers too much when you press any keys, it is likely that the window is too small; enlargen it slightly.

To quit tio, type Ctrl-T, then type Q.

IMPORTANT NOTES: 

1. The text-based interface makes use of the function keys F1-F4. If you're using a laptop, you may need to hold down a Fn button too (the precise details may vary).

2. Some environments may override the function keys for their own use. For instance, with Xfce Desktop Environment, the F1 key is used to display the shell/terminal help. You will need to disable that, by going to **Edit->Preferences** in your shell/terminal, then select the **Shortcuts** tab, scroll down the list and you'll see F1 is assigned to the action called **Contents**. You could clear the shortcut, provided you're ok with not seeing the help info.


