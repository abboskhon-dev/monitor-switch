# monswitch

A native monitor switcher. It skips the monitor's buttons and makes switching
between my PC and Mac faster.

Run it on the PC (Linux or Windows) and the monitor goes to the Mac. Run it on
the Mac and it goes back.

## Build

```
make                # Linux or Mac
make monswitch.exe  # Windows, built from Linux with gcc-mingw-w64-x86-64
```

## Use

```
./monswitch      # switch now
./monswitch -n   # dry run: find the monitor, change nothing
```

Bind it to a hotkey. I use Super+F12 on Linux.

## Other monitors

The defaults are for my Hansung. For another monitor, pass its details:

```
./monswitch -m DEL -i 0x0f
```

`-m` is the monitor's three-letter maker code. The Mac ignores it and uses
the first external display. `-i` is the number of the input to switch to.

On Linux, `ddcutil detect` shows the maker code. `ddcutil getvcp 60` shows
the number of the input you are on now.

## Notes

- The Mac needs Apple Silicon.
- Only tested on Linux so far.

## License

[MIT License, minus Claude](LICENSE) excludes Anthropic’s Claude models from the permission to use this software.
