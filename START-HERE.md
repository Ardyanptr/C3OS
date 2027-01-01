# Your first C3OS edit

Open [main.cpp](C3OS/src/main.cpp). Start with `setup()`, which runs once
at startup. Then read `loop()`, which runs repeatedly to check buttons,
update apps and redraw the screen when needed.

## Follow one button press

1. Find `btnDown.attachClick` in [MenuInput.inc](C3OS/src/runtime/MenuInput.inc).
   The code inside `[]() { ... }` runs when you click Down.
2. `notifyUserActivity()` resets the sleep timer.
3. `moveMenuSelection(false)` moves the selection down. The parameter is
   called `moveUp`, so `true` means up and `false` means down.
4. In [Launcher.inc](C3OS/src/runtime/Launcher.inc), `updateScroll()` adjusts
   the scroll position and `renderMenu(false)` draws the menu.

Want to see how the selected app opens? Follow `btnOK.attachClick` next.

## Where the fuck did row 3 go?

A three-row menu starts at 0, so the rows are 0, 1 and 2. Press Down on
row 2 and the code calculates `(2 + 1) % 3`. The `%` operator gives you
the remainder after division. Three divided by three leaves 0, so you're
back at the top. Try working out what happens when you press Up on row 0.

## Try two small changes

First, find `runBootMenu()` in `main.cpp`. Change `"C3OS Ready"` to
`"Hello!"`, keeping the quotes. Save the file and run this command from
the folder containing this guide.

```powershell
pio run -d C3OS
```

This builds the firmware. To see the new message, upload the firmware to
the ESP32-C3 and choose normal boot.

Next, find `handleLongPressScroll()` in `MenuInput.inc`. Change the delay
reduction from 20 ms to 10 ms. Will the menu reach top speed sooner or
later? Make a prediction, rebuild, upload and hold Down to check.

## Working on the Pico

In [Pico main.cpp](C3RP2040/src/main.cpp), `loop()` handles commands while
`loop1()` runs on the second core. During a benchmark, each core calls
`countIterations()` for its half of the grid. Build with `pio run -d C3RP2040`.
