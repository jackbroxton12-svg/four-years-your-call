# Four Years, Your Call - STM32 version

Same game as the PC version (6 rooms, years 1-5, Easy/Hard, 3 characters, 3+ puzzles, win screen),
rebuilt to run on a Nucleo board with no C library.

You play it in a terminal program (PuTTY or Tera Term) over the board's USB cable. The ST-LINK part of the
Nucleo shows up on your PC as a COM port, and the game prints to it and reads your keys from it.
(An older option, the debugger console through semihosting, is still in the code: set `PORT_UART` to 0 in `port.h`.)

Board: **Nucleo-L476RG**. The USB serial code uses that board's USART2 (pins PA2/PA3).
For another Nucleo, set `PORT_UART` to 0 or ask for a version for it.

## Files

| File | What it is |
|---|---|
| `game.c` | The game |
| `port.h` | Tiny built-in replacement for the C library, plus the USB serial setup |
| `asm_utils_arm.s` | The assembly part: output (`asm_puts_uart`), stat clamping, range check, array sum, stat changes, random numbers |
| `stm32_main.c` | A 5-line `main()` that calls `game_main()` (delete `main.c`; this replaces it) |

## Run it

1. Put the four files in the project's `src` folder (replace older copies). Delete the generated `main.c`.
2. Build (Ctrl+B). It should end with `0 errors`.
3. Plug the Nucleo in with the USB cable. Find its COM port: Windows Device Manager > Ports (COM & LPT) >
   "STMicroelectronics STLink Virtual COM Port (COMx)".
4. Open PuTTY or Tera Term: connection type Serial, that COM port, speed 115200, 8 data bits, no parity,
   1 stop bit, no flow control.
5. Start the program from Eclipse (Debug, then Resume/F8, or Run). Press the black RESET button on the board any
   time to start the game over; once the program is loaded it keeps running without the debugger.
6. The title screen appears in the terminal. Type a key, press Enter.

## Settings in `port.h`

- `PORT_UART` (default 1): 1 = USB serial, 0 = debugger console (semihosting, needs `monitor arm semihosting enable`).
- `PORT_ECHO` (default 1 with USB serial): the game shows the keys you type. If every key shows twice, set it to 0.

## Size

About 25 KB of flash and 152 bytes of static RAM (clang `-Os`, Cortex-M4).

## What was and was not tested

Tested on a PC, not on a board:
- The game logic ran end to end with a scripted player: Easy win, Hard win, tutoring pass and fail, counseling leave and withdraw.
- The mini `printf` matched the normal C library on 1,882 test cases.
- Every assembly routine, including the USB serial output, ran in a Thumb instruction simulator (13,502 checks, plus
  21 serial-output cases against a pretend USART that is only sometimes ready) with the expected results.

Not tested: a real board. The serial port setup (clock, pin and baud-rate registers) follows the STM32L476 manual
but has not run on hardware.
