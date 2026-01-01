# Fast Calendar (Desktop)

A lightweight, cross-platform desktop calendar built with GLFW, OpenGL 2, and
Dear ImGui. It includes day/week/month views, drag-to-create, drag-to-resize,
recurrence, and reminders stored locally in SQLite.

## Build

Dependencies (via CMake FetchContent):
- GLFW
- Dear ImGui

System dependency:
- SQLite3 (macOS and most Linux distros ship it)

Build steps:

```sh
cmake -S . -B build
cmake --build build
```

## Run

```sh
./build/calendar
```

## Notes

- Events are stored in `calendar.db` in the working directory.
- Recurrence is implemented with daily/weekly/monthly/yearly rules, interval,
  optional count, and optional until date.
- Reminders are stored but not yet surfaced with notifications.
