# 10 kHz - 500 MHz Signal Generator / VFO

This repository contains the files to create a signal generator / VFO board. The project can be operated via USB Serial, or by adding a TFT screen and buttons.

The project uses a Pi Pico board, the source code for that is in the vfo_os folder.

<img src="misc/connectors-render.png" width="60%">

# Printable Circuit Diagram

[Click here to download the PDF schematic](https://raw.githubusercontent.com/shabaz123/sig_gen_vfo_500M/main/vfo-mainboard/vfo-schematic.pdf)

# Main Board

<img src="vfo-mainboard/vfo-board-render.png" width="50%">

<img src="vfo-mainboard/vfo-schematic.png" width="50%">

# Optional End Panel

If you're using the project via USB Serial, then this can serve as an optional front panel.

<img src="rear-panel/rear-panel-render.png" width="50%">

If you're planning to use the TFT and buttons (see further below) then this end panel is at the rear : )

# PCB Files

Upload the following files to any PCB manufacturer. At a minimum, the Main Board is needed, which will allow control via USB Serial. 

Add the end panel to the order, if you wish to fit the project in a Hammond 1593W enclosure.

[Click here to download the Main Board Gerber zip file](https://raw.githubusercontent.com/shabaz123/sig_gen_vfo_500M/main/vfo-mainboard/vfo_mainboard_rev1_gerbers.zip)

[Click here to download the optional end panel PCB Gerber zip file](https://raw.githubusercontent.com/shabaz123/sig_gen_vfo_500M/main/rear-panel/vfo_rear_gerber_rev1.zip)

If you wish to use a TFT and buttons, then refer to the [display_284x76 repository](https://github.com/shabaz123/display_284x76).


# Parts List

| Reference                | Qty | Value              | Footprint                                                   |
| ------------------------ | --- | ------------------ | ----------------------------------------------------------- |
| C1,C5                    | 2   | 10u                | Tantalum Capacitor Case B 10uF 10V                          |
| C2                       | 1   | 100n               | 0805 Capacitor                                              |
| C3                       | 1   | 10u                | 10uF 25V Electrolytic Capacitor 6.3mm dia                   |
| C4                       | 1   | 2.2u               | 2.2uF 16V Electrolytic Capacitor 5mm dia                    |
| C6                       | 1   | 100n               | 0603 Capacitor                                              |
| FB1,FB2,FB3              | 3   | FBEAD              | 0805 Ferrite Bead, example: BLM21AG121SH1D                  |
| J1                       | 1   | FFC_FPC_20WAY      | 1mm pitch Example: GCT FFC3B11-20-T                         |
| J2, J4, J5               | 3   | SMA Edge Conn      | 9.5mm wide, 1.6mm PCB thickness SMA connector               |
| J3                       | 1   | DC 2.1mm Socket    | Example: PJ-102A or Wurth 694106301002                      |
| J6                       | 1   | 2x4 WAY IDC Header | 0.1" 2x4 WAY (NOTE: footprint is for 2x5, but use 2x4 way!) |
| Q1                       | 1   | Si2301             | Example: NX2301P SOT-23 P-ch MOSFET                         |
| Q2,Q3                    | 2   | BC847              | NPN BJT SOT-23                                              |
| R1,R2,R4,R5,R6,R8,R9,R11 | 8   | 10k                | 0805 Resistor                                               |
| R3,R12,R13               | 3   | 100R               | 0805 Resistor                                               |
| R7,R10                   | 2   | 100k               | 0805 Resistor                                               |
| U1                       | 1   | Pi Pico            | Pi Pico without headers                                     |
| U2                       | 1   | CMT2300A           | CMT2300A Module e.g. CMT2300ATR4-GC C42381994               |
| U3                       | 1   | TCA9554PWR         | TSSOP-16 I/O Expander                                       |
| U4                       | 1   | LM7805             | TO-220 5V Regulator                                         |
| U5                       | 1   | 74LVC1G126         | SOT23-5 Buffer                                              |
| U6                       | 1   | Si5351A            | Si5351A Module, e.g. from Adafruit                          |
| n/a                      | 1   | 8-way IDC Cable    | Male-to-Female IDC Cable 2x4 pin, or 10-way DIL header      |
| n/a                      | 1   | 1593W              | Hammond Enclosure                                           |
| n/a                      | 3   | No.4 × 1/4inch     | 2.8 or 2.9mm x 6 or 6.35 mm Self Tap Pan Head Screws        |

NOTE: For the expansion port, a 10-way (2x5) DIL header will fit, otherwise, possibly an 8-way (2x4) IDC cable could be used but they are harder to find.

NOTE2: The #4-1/4" or 2.8 or 2.9 mm screws (6 or 6.35 mm long) are needed to screw the main PCB into the Hammond enclosure (these are not supplied with the enclosure).
