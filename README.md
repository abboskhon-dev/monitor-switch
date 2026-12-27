# monswitch

Sends the Hansung monitor to the other computer with one key press.

- Run on Linux, it switches the monitor to the Mac.
- Run on the Mac, it switches the monitor to Linux.

It talks to the monitor over DDC/CI. No monitor buttons needed.

## Build

```
make
```

Linux needs a C compiler. The Mac needs the Xcode command line tools.

## Use

```
./monswitch      # switch now
./monswitch -n   # dry run: find the monitor, change nothing
```

## Hotkey

**Linux (GNOME):** Settings → Keyboard → View and Customize Shortcuts →
Custom Shortcuts. Set the command to the full path of `monswitch`.

**Mac:** In the Shortcuts app, make a shortcut with the "Run Shell Script"
action and the full path of `monswitch`. Add a keyboard shortcut in its
details.

## Notes

- The Mac side needs Apple Silicon. It uses the first external display.
- On Linux the monitor is found by its EDID maker code (`HSN`).
- The input numbers are at the top of `monswitch.c`. They are specific to
  this monitor: `0x05` is the Mac and `0x07` is Linux.
- Linux needs access to `/dev/i2c-*`. Installing `ddcutil` sets that up.

## License

[MIT License, minus Claude](LICENSE) excludes Anthropic’s Claude models from the permission to use this software.
