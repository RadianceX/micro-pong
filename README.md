# micro-pong

Ping-pong for the Infineon CY8CKIT-062-WIFI-BT with the CY8CKIT-028-TFT shield: single player against
the computer, or two boards over Bluetooth LE.

## Playing

| Where | Control |
|---|---|
| Menus | Slider left end: up, right end: down. BTN0: select. BTN1: back |
| Match | Slider: your paddle (always the bottom one). First to 7 wins |
| Match | BTN1: pause. The pause menu offers RESUME and EXIT; BTN1 again also resumes |
| Main menu | SW2: switch between the Bluetooth and the simulated radio |

**Co-op:** open CO-OP on both boards. The list shows the other boards, strongest signal first. Pick one;
both players get a YES/NO question and the match starts when both said yes. Either player can pause or
resume, and it applies to both boards. If one leaves, the match ends and the
other returns to the list.

If the connection drops during play, both boards freeze the match, reconnect by themselves and continue with
the same score. After 10 seconds without success the match ends (BTN1 ends it sooner). A connection lost
during a pause ends the match.

**Co-op with one board:** press SW2 in the main menu so that it shows `RADIO: SIMULATED`. Four simulated
players appear. They run the same game code as the board, over a simulated link with delay and 5% loss.

| Player | Behavior |
|---|---|
| ALICE | Accepts. Her radio drops out for 4 seconds once per match |
| BOB | Accepts, invites you after a while, and pauses each match once |
| CAROL | Refuses |
| DAVE | Is out of reach |

## Building

ModusToolbox 3.9 with its GCC (`mtbgccpackage`) and the programming tools are needed.

```bash
cd pong-062
make getlibs
make -j8 program
```

## Testing

PC tests of the game, its protocol and the co-op session:

```bash
make -C tests/unit test
```

On a connected board (needs Python with Pillow; `/dev/ttyACM0` must be free). It plays through all screens
and saves screenshots to the given directory:

```bash
python3 tests/board/test_board.py /tmp
```

Real Bluetooth, with this Linux PC as the second player (needs python3-dbus and python3-gi):

```bash
python3 tests/board/test_ble.py
```

To play against the PC yourself, start `python3 tests/board/pc_peer.py wait --seconds 900` and pick it on the board.

How it works inside: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
