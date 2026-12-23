# Licenses and credits

Everything written for this project is under the [BSD Zero Clause License](LICENSE): do what you
like with it, no conditions. Some files in this repository come from others and keep their licenses:

| Files | Owner | License |
|---|---|---|
| `pong-062/bsps/` | Infineon / Cypress | Apache-2.0, see the `LICENSE` and `EULA` in that directory |
| `pong-062/Makefile` | Infineon / Cypress, modified | Apache-2.0 |
| `pong-062/source/FreeRTOSConfig.h` | Amazon, Infineon, modified | MIT |
| `tests/unit/vendor/unity/` | Mike Karlesky, Mark VanderVoord, Greg Williams | MIT |

## Libraries in the firmware

`make getlibs` downloads these from Infineon. They are not part of this repository, and you accept their
terms by using them. The full texts are in `mtb_shared/<library>/`.

| Library | License |
|---|---|
| mtb-pdl-cat1, mtb-hal-cat1, core-lib, core-make, recipe-make-cat1a, cmsis, abstraction-rtos, clib-support, retarget-io, cat1cm0p, udb-sdio-whd, display-tft-st7789v | Apache-2.0 |
| freertos | MIT |
| btstack, btstack-integration, bt-fw-mur-cyw4343w, capsense | Infineon / Cypress end user license agreement |

**Compiled firmware is not free to share.** It contains the libraries of the last row, whose agreement
allows distribution in binary form only when installed on an Infineon product. That is why there are
no firmware downloads here. The game itself (`game/`) uses none of them and is free to go anywhere.

## Trademarks

Infineon, PSoC, CAPSENSE, AIROC and ModusToolbox are trademarks of Infineon Technologies AG or its
affiliates. Bluetooth is a trademark of Bluetooth SIG, Inc. This project is not affiliated with them.
