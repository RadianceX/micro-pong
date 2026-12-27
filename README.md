# micro-pong

Ping-pong for the Infineon PSoC 6: play against the computer, or against a second board over
Bluetooth LE. You steer with the board's CapSense slider.

| | | |
|---|---|---|
| ![Main menu](docs/img/menu.png) | ![Match](docs/img/match.png) | ![Pause menu](docs/img/pause.png) |
| ![Difficulty](docs/img/difficulty.png) | ![List of opponents](docs/img/pairing.png) | ![Invitation](docs/img/invitation.png) |
| ![Reconnecting](docs/img/reconnecting.png) | | |

- **Single player** against the computer on three levels, all of which can be beaten
- **Co-op** over Bluetooth LE: opponents are listed by signal strength, and both players must agree
- **Pause** on both boards at once, and automatic **reconnect** with the score kept
- **Simulated opponents**, so co-op can be tried with a single board
- Portable game code in plain C with unit tests, and scripted tests on the real board

## Hardware

- [CY8CKIT-062-WIFI-BT](https://www.infineon.com/cms/en/product/evaluation-boards/cy8ckit-062-wifi-bt/)
  (PSoC 6 with CYW4343W), one per player
- CY8CKIT-028-TFT shield, which is included with that kit

## Playing

| Where | Control |
|---|---|
| Menus | Slider left end: up, right end: down. BTN0: select. BTN1: back |
| Match | Slider: your paddle, always the bottom one. BTN1: pause. First to 7 wins |
| Pause | Slider: RESUME or EXIT. BTN0: select. BTN1: resume |
| Main menu | SW2: switch between the Bluetooth and the simulated radio |

### Single player

SINGLE PLAYER asks for the difficulty. The levels differ mainly in how often the computer misses. The
choice is kept until the board is switched off.

| Level | The computer misses about |
|---|---|
| EASY | 1 ball in 6 |
| NORMAL | 1 ball in 10 |
| HARD | 1 ball in 20 |

### Co-op

Open CO-OP on both boards and pick the other one from the list. Both players get a YES/NO question,
and the match starts when both said yes. Either player can pause or resume for both. If one leaves,
the match ends and the other returns to the list.

If the connection drops during play, both boards freeze the match, reconnect by themselves and
continue with the same score. After 10 seconds without success the match ends; BTN1 ends it sooner. A
connection lost during a pause ends the match.

### Co-op with one board

Press SW2 in the main menu so that it shows `RADIO: SIMULATED`. Four simulated players appear. They run
the same game code as the board, over a simulated link with delay and 5% loss.

| Player | Behavior |
|---|---|
| ALICE | Accepts. Her radio drops out for 4 seconds once per match |
| BOB | Accepts, invites you after a while, and pauses each match once |
| CAROL | Refuses |
| DAVE | Is out of reach |

## Building

You need [ModusToolbox](https://www.infineon.com/modustoolbox) 3.9 with its GCC (`mtbgccpackage`) and
the programming tools. With the board connected to its KitProg USB port:

```bash
cd pong-062
make getlibs
make -j8 program
```

## Testing

The game, its protocol and the co-op session, on a PC (`sanitize` instead of `test` adds memory checks):

```bash
make -C tests/unit test
```

All screens on a connected board. Needs Python with Pillow, and `/dev/ttyACM0` must be free. Screenshots
are saved to the given directory:

```bash
python3 tests/board/test_board.py /tmp
```

Real Bluetooth, with a Linux PC as the second player (needs python3-dbus and python3-gi):

```bash
python3 tests/board/test_ble.py
```

To play against the PC yourself, run this and pick `PONG-PC` on the board:

```bash
python3 tests/board/pc_peer.py wait --seconds 900
```

Formatting, documentation and MISRA C:2012 (needs clang-format, doxygen, cppcheck and a finished build):

```bash
make -C tests/static
```

Co-op has been tested between a board and a PC over real Bluetooth, and with the simulated players. It
has not been tried with two boards yet.

## Repository

| Path | Contents |
|---|---|
| `game/` | The game: rules, computer player, screens, co-op protocol, simulated radio. No vendor code |
| `pong-062/` | The board's application: display, CapSense, Bluetooth, debug UART |
| `tests/` | Unit tests, board tests and static checks |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | How it works inside |
| [docs/MISRA.md](docs/MISRA.md) | MISRA C:2012 check, with every deviation and its reason |

## License

[BSD Zero Clause](LICENSE): use it for anything, no conditions. Files and libraries from Infineon and
others keep their own licenses, and those of the Bluetooth and CapSense libraries restrict sharing
compiled firmware: see [CREDITS.md](CREDITS.md).
