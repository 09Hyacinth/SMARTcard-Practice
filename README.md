# SMARTcard Practice (Contactless)

Windows console app for reading and writing a contactless smart card over **PC/SC** (`winscard`).

## Features

- Detect a reader and connect to the card
- Read card UID and the 4 bytes at block 4
- Write up to 4 characters to block 4
- Clear block 4 (write zeros)

## Requirements

- Windows
- PC/SC-compatible contactless reader
- Visual Studio (C++ desktop workload)

## Build

Open `SMARTCARD_contactless.slnx` (or the `.vcxproj`) in Visual Studio and build.

## Run

1. Plug in the reader and place a card on it.
2. Run the built executable.
3. Use the console menu to read, write, or delete block data.
