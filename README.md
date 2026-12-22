# Pebble Round Timer

A multi-timer app for the **Pebble Round 2** (`gabbro`) built around its touch screen. Timers are
started from a circular digit dial instead of the Up and Down buttons, and the main screen keeps a
list of every timer that is running or paused.

| Setting a timer                                            | Running timer                                              |
| :--------------------------------------------------------: | :--------------------------------------------------------: |
| ![Setting a timer](assets/screenshots/setting_timer.png)   | ![Running timer](assets/screenshots/running_timer.png)     |

| Timer list                                                 | Completed timer                                            |
| :--------------------------------------------------------: | :--------------------------------------------------------: |
| ![Timer list](assets/screenshots/timer_list.png)           | ![Completed timer](assets/screenshots/completed_timer.png) |

## Install

* [Pebble Official Appstore](https://apps.repebble.com/6b1d3c66460715000af3ad7e)
* [Rebble Appstore](https://apps.rebble.io/en_US/application/6b1d3c66460715000af3ad7e)

## Using multiple timers

The app opens on the timer list when there are timers, or straight into the dial when there are none.

### Timer list

- Up to 8 timers are kept. Adding a ninth drops the oldest timer.
- **Swipe up / down** (or press Up / Down) to move through the list. The list wraps from the bottom back to the top and from the top to the bottom.
- **Tap the center row** (or press Select) to open that timer.
- Select **`+ NEW TIMER`** to create another timer.
- Each row shows the remaining time (or the original duration once stopped), a play / pause / stop
  icon, and a progress bar.
- Duplicated timers are removed once they've finished.

### Setting a time

The dial contains the digits `0` through `9` arranged clockwise, with `0` at the top. Time is entered
one field at a time, starting with **minutes**, then **seconds**. Use **Back** to reach **hours**.

- **Tap a digit** to start a two digit value for the current field. The second digit commits the value
  and selects the next field automatically.
- **Tap `0` on an empty field** to skip that field and move on.
- **Tap `0` after a single digit** to complete the value and advance, so `1` then `0` enters `10`.
- **Press Select** (or tap the center above the button) to commit a single digit and move from
  minutes to seconds. Press it again on seconds to start the timer.
- **Tap the `START` button** at any time to create and start the timer.
- **Tap the hours, minutes, or seconds value** to focus that field.
- Completing the seconds field starts the timer automatically and opens its detail screen.
- Setting a duration that matches a stopped or paused timer replaces that timer with the new one.
  Running timers are left alone.
- **Up / Down** adjust the active field by one. Holding either button scrolls quickly and speeds up
  after a moment. Minutes and seconds wrap from `59` to `0` and back; hours wrap from `99` to `0`.
- **Back** steps from seconds back to minutes. On minutes it steps back to hours; pressing Back
  again on hours closes the editor and returns to the previous screen.

A zero duration is ignored; enter at least one second.

### Timer detail

- **Tap the center** to pause, resume, or restart a finished timer.
- **Edit** (top action bar icon, or Up) reopens the dial with the timer's original duration.
- **Play / pause** (middle action bar icon, or Select) pauses or resumes the timer.
- **Delete** (bottom action bar icon, or Down twice) removes the timer. The first press shows
  `PRESS DELETE AGAIN`.
- **Long press Select** restarts the timer from its original duration.
- The current clock time is shown in a smaller font below the countdown.
- A finished timer shows `0:00` with its original duration underneath (`SET 10:00`).
- **Back** returns to the timer list.

The detail screen uses the same right-side action bar layout and edit / play / pause / delete icons as
Pebble's Timer app.

## Background behavior

- All timers run independently. Ending one does not affect the others.
- When a timer finishes it vibrates for 20 seconds and shows a **TIME'S UP** detail screen. Tapping
  the screen or pressing any button stops the alarm.
- Closing the app schedules a WakeUp for the nearest running timer, so it can alert you while the app
  is closed. Leaving the app open keeps checking all running timers.
- A running last-viewed timer is shown under the app name in the launcher with a live countdown.
  Paused or finished timers are not shown there.
- Timers and their running/paused state are saved in persistent storage.

## Building

```sh
pebble build
```

### Install on a connected Pebble Round 2

In the Pebble app:

1. Enable "Use LAN developer connection" (Settings > Phone > Connectivity)
2. Enable "Dev Connection" (Devices > Hamburger menu)
3. Install:

    ```sh
    pebble install --phone <phone-ip>
    ```

### Running via the emulator

```sh
pebble install --emulator gabbro
```

## Notes

- Timer values, the current clock time and the number dial use the LECO font from Pebble's Timer app.

- The app targets `gabbro` only. The layout and touch handling rely on the Round 2's 260x260 round,
  touch-capable display.
- Up and Down adjust the active field while setting a time. On the timer list they navigate; on the
  detail screen they open edit or delete. The touch dial remains the primary time input.
- The timer list model comes from Pebble's original
  [Timer app](https://github.com/pebble/pebble-apps/tree/main/timer).
