# Architecture

micro-pong follows micro-doom's layering: portable game code that knows nothing about the
board, and a ModusToolbox application that implements the board side.

```
game/                 Portable C11. No vendor headers, no globals: everything lives in structs.
  pong.*              Rules and physics (fixed point), score, serving
  ai.*                Computer player (single player with three levels, and the simulated remote player)
  proto.*             Packet encoding (at most 20 bytes, fits the default BLE ATT MTU)
  link.h              The transport contract: discovery, connect, send, events
  fake_link.*         Simulated radio: virtual peers, RSSI drift, latency, jitter, packet loss
  sim_peer.*          The remote end behind the fake radio: a second, complete app instance
  timing.h            Comparing clocks that wrap around
  app.*               Screens and co-op session state machine
  render.*  font.*    Draws an app into a 320x240 8-bit indexed frame
pong-062/             ModusToolbox application for CY8CKIT-062-WIFI-BT + CY8CKIT-028-TFT
  source/             Display, CapSense, debug UART, BLE link, main loop
tests/unit/           PC tests (Unity) of everything in game/
tests/board/          Tools and tests for a real board: UART control, scripted play, PC as BLE peer
tests/static/         Formatting, documentation and MISRA checks
```

## Playing field

The CapSense slider is horizontal, so paddles move horizontally: you are always at the bottom of
the screen and the opponent is at the top. In co-op the guest's view is the host's field rotated
by 180 degrees, so both players see themselves at the bottom.

## Link contract

`link.h` is a table of functions. The app polls it; no callback ever enters game code.
Two implementations exist and the app cannot tell them apart:

- `ble_link.c` (board): every device on the pairing screen advertises and scans at the same time.
  The player who picks an opponent connects as GATT client; packets travel as writes without
  response one way and notifications the other way. Bluetooth callbacks run in the stack's tasks
  and only push into queues that the game task drains.
- `fake_link.c` (board and PC): several virtual peers. The remote side is not a script: it is a
  second `app_t` driven by the AI, connected through a lossy, delayed packet pipe. The same
  session code therefore runs on both ends, as with two boards.

## Co-op session

1. **Pairing**: peers with the right magic and protocol version, sorted by signal strength.
2. **Confirm**: picking a peer connects and shows a YES/NO question on *both* screens. Each side
   repeats a `LOBBY` packet with its current answer ten times per second, so a lost packet only
   costs time. When both answers are yes the game starts; any NO, disconnect or timeout ends it.
3. **Game**: the player who connected is the host and runs the physics. The host sends `STATE`,
   the guest sends `INPUT` (its paddle position). The guest predicts between states by running
   the same physics and shows its own paddle without delay.
4. Packets carry a sequence number; stale ones are dropped. A side that hears nothing for
   0.7 s freezes the match.
5. **Pause**: either player can pause and resume. `STATE` and `INPUT` carry a counter of pause
   changes (odd: paused), and each side adopts the higher one. Repeating it in every packet makes it
   immune to loss, and simultaneous presses end up as one change. After resuming the ball waits 1 s.
6. **Reconnect**: when the radio reports a lost link, or after 3 s of silence, the host dials the guest
   again and the guest makes itself visible. The first match packet that arrives ends the freeze; the
   host's state is what counts, and the ball waits 1 s. The match ends 10 s after it froze, or when the
   other side answers that its match is over. A paused match is not reconnected but ends.

### Who picks whom at the same moment

A device that is dialing cannot be dialed. If two players pick each other simultaneously, the one
with the higher address dials almost without pause and the lower one leaves gaps in which it can be
reached, so one connection comes up quickly. Both had picked each other, so both see the question.

## Bluetooth details

- The CYW4343W has the same factory address on every kit. The firmware sets its own public address:
  `00:A0:50` plus 24 bits of a hash of the PSoC's unique ID. The name is `PONG-` plus the last four
  digits.
- Advertisement: flags, manufacturer data `FFFF "uPNG" <protocol version>`, complete name. `FFFF` is
  the company ID reserved for tests; a product would need its own. Other protocol versions are
  not listed.
- Service `8f1d0001-6d69-6372-6f50-6f6e67000001`, one characteristic `...0002` (write without
  response, notify). A connection counts as established when notifications are enabled. A central
  that does not do that within 4 s is disconnected.
- The link is neither encrypted nor paired: it carries paddle positions.
- If Bluetooth does not start, the pairing screen says so. It never switches to the simulated radio
  by itself.

## Board application

One game task (about 60 Hz, lowest priority) reads the input, ticks the app, renders and sends the
changed display rows. The Bluetooth stack's tasks run above it. The display driver's delays need the
FreeRTOS scheduler, so the display and CapSense are initialized inside the game task.

SW2 switches between the Bluetooth and the simulated radio while the main menu is shown.

The debug UART (460800 baud) accepts the commands listed at the top of `debug_uart.c`. They go through
the same input structure as the CapSense pads. `FRAME` returns the frame buffer and `PANEL` what the
display controller has in its own memory.
