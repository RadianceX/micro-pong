# MISRA C:2012

Our own code, `game/` and `pong-062/source/`, is checked against MISRA C:2012 with the free addon of
[cppcheck](https://cppcheck.sourceforge.io) (2.19). No finding is open except the ones listed here.

```bash
make -C pong-062 build          # the check uses its compile database
make -C tests/static misra
```

`misra.py` reads the two tables below, so a finding that is not explained here fails the check.
Each file is analysed with the board's compiler options and macros, then all files together for the
rules that concern the whole program.

What this does not claim:

- The addon covers most rules, not all of them, and none of the directives. Directives that apply
  here were considered by hand; dynamic memory (directive 4.12) is used by FreeRTOS, the Bluetooth
  stack and `ble_link.c`, for responses which the stack frees later.
- Third-party code (ModusToolbox libraries, the board support package, Unity) and our tests are
  outside the scope.
- This is a check by the authors, not a certification.

## Deviations

The third column limits a deviation to files, the fourth to lines, both as regular expressions.

| ID | Rules | Files | Lines | Why |
|---|---|---|---|---|
| D-01 | 21.6 | `.*` | `printf\(\|setvbuf\(` | `printf` is the debug UART's output and `snprintf` formats the texts on the screen. Lengths are bounded, and results are not needed. |
| D-02 | 11.4 | `display\.c` | `GPIO_PRT` | Port registers are reached through the vendor's addresses. The parallel bus needs direct writes to be fast enough. |
| D-03 | 11.5 | `fake_link\.c\|ble_link\.c` | `ctx\|pvPortMalloc` | `void *ctx` lets the game use any radio without knowing its type; it is converted back only by the functions that belong to it. `pvPortMalloc` returns `void *`. |
| D-04 | 11.8 | `debug_uart\.c` | `cyhal_uart_write` | The vendor's parameter lacks `const`; the function only reads. |
| D-05 | 19.2 | `ble_link\.c` | `_data_t \*data` | The Bluetooth stack passes its events as unions. Only the member that belongs to the event is read. |
| D-06 | 10.1, 10.4, 10.8 | `ble_link\.c` | `UUID(16\|128)` | The arithmetic is inside the vendor's macros for GATT tables. |
| D-07 | 15.5 | `.*` | `return` | Advisory rule, not applied: early returns for "nothing to do" are easier to read here than nesting. |

## False positives

| ID | Rules | Files | Lines | Why |
|---|---|---|---|---|
| F-01 | 9.3 | `app\.c` | `= a->peers\[` | A structure is copied; no array is initialised. |
| F-02 | 8.7 | `main\.c` | `^void vApplication` | FreeRTOS calls these hooks, so they need external linkage. |
| F-03 | 17.3 | `main\.c` | `mallinfo\(\)` | Declared in `<malloc.h>`, which cppcheck does not see. |
| F-04 | 2.5 | `FreeRTOSConfig\.h` | `#define` | The FreeRTOS kernel uses these macros. |
| F-05 | 7.4 | `ble_link\.c` | `device_name\[\]` | An array is initialised; no pointer to the literal exists. |
