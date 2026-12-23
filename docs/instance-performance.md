# D-20 multi-instance measurements

Local development after 0.1.60, based on 591b9be99220 with uncommitted changes.
Earlier timing and coverage figures elsewhere describe earlier builds. These
are two short synthetic runs on one Mac, using the native Release processor
and privately supplied firmware at 48 kHz. They are not Logic, Windows or
physical device measurements. The runs were taken during development, not
a controlled before/after comparison.

Run `D20ShellTest --release-matrix FIRMWARE_DIRECTORY SOUND_DIRECTORY`
on macOS. Use a quiet machine and record the buffer preference. This test
adds instances to one process, waits a second, samples quiet CPU for one
second and measures panel and virtual keyboard work for half a second each
with callbacks suspended. Each playback cell schedules one second of callbacks
with a MIDI note and release. The driver runs instances serially and their
workers run concurrently. CPU is process time as a percent of one core.
RSS is the entire process including shared code and allocator effects.

| Run | Instances | Quiet % | Panel % | Keyboard % | Playback % range | RSS MiB range |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 0.0015 | 4.8 | 4.4 | 7.7–17.1 | 18.4–18.4 |
| 1 | 4 | 0.0032 | 40.8 | 33.7 | 67.6–82.9 | 28.5–28.7 |
| 1 | 8 | 0.0033 | 46.9 | 40.7 | 87.0–133.0 | 25.8–26.1 |
| 1 | 16 | 0.0034 | 78.2 | 78.1 | 151.6–183.3 | 52.5–53.1 |
| 2 | 1 | 0.0020 | 9.5 | 7.7 | 13.1–20.6 | 18.6–18.7 |
| 2 | 4 | 0.0015 | 20.8 | 21.6 | 33.6–41.0 | 28.4–28.5 |
| 2 | 8 | 0.0014 | 41.7 | 39.8 | 90.7–97.0 | 25.7–41.3 |
| 2 | 16 | 0.0025 | 94.9 | 114.6 | 197.6–283.3 | 39.7–47.7 |

Restart measures the group from prepare through return of its first callbacks.
It excludes the time to hear a note. Driver late counts missed group deadlines.
Render late counts per-instance worker queue plus processing times longer
than a block. The existing pipeline can absorb some misses. Missing frames
and dropped blocks are totals across the instances in each cell.

| Run | Instances | Frames | Playback % | Restart µs | Driver late | Render late | Missing frames | Dropped blocks |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 32 | 8.6 | 43 | 0 | 2 | 0 | 0 |
| 1 | 1 | 64 | 7.7 | 5 | 0 | 0 | 0 | 0 |
| 1 | 1 | 128 | 9.6 | 6 | 0 | 0 | 0 | 0 |
| 1 | 1 | 256 | 17.1 | 7 | 4 | 0 | 0 | 0 |
| 1 | 4 | 32 | 67.6 | 54 | 0 | 0 | 0 | 0 |
| 1 | 4 | 64 | 82.9 | 32 | 4 | 40 | 0 | 0 |
| 1 | 4 | 128 | 78.1 | 23 | 0 | 3 | 0 | 0 |
| 1 | 4 | 256 | 71.5 | 31 | 0 | 0 | 0 | 0 |
| 1 | 8 | 32 | 133.0 | 74 | 8 | 143 | 0 | 0 |
| 1 | 8 | 64 | 100.1 | 77 | 9 | 110 | 0 | 0 |
| 1 | 8 | 128 | 102.1 | 261 | 3 | 42 | 0 | 0 |
| 1 | 8 | 256 | 87.0 | 33 | 25 | 171 | 25600 | 0 |
| 1 | 16 | 32 | 172.8 | 79 | 24 | 619 | 0 | 0 |
| 1 | 16 | 64 | 183.3 | 60 | 16 | 419 | 0 | 0 |
| 1 | 16 | 128 | 151.6 | 157 | 2 | 130 | 0 | 0 |
| 1 | 16 | 256 | 157.7 | 60 | 0 | 25 | 0 | 0 |
| 2 | 1 | 32 | 20.6 | 83 | 41 | 33 | 0 | 0 |
| 2 | 1 | 64 | 18.0 | 12 | 6 | 8 | 0 | 0 |
| 2 | 1 | 128 | 13.1 | 9 | 0 | 0 | 0 | 0 |
| 2 | 1 | 256 | 14.2 | 5 | 0 | 0 | 0 | 0 |
| 2 | 4 | 32 | 41.0 | 86 | 0 | 2 | 0 | 0 |
| 2 | 4 | 64 | 36.9 | 17 | 0 | 0 | 0 | 0 |
| 2 | 4 | 128 | 33.6 | 11 | 2 | 14 | 0 | 0 |
| 2 | 4 | 256 | 35.0 | 14 | 0 | 0 | 0 | 0 |
| 2 | 8 | 32 | 90.7 | 45 | 7 | 139 | 0 | 0 |
| 2 | 8 | 64 | 97.0 | 28 | 0 | 0 | 0 | 0 |
| 2 | 8 | 128 | 91.1 | 32 | 66 | 588 | 4480 | 0 |
| 2 | 8 | 256 | 95.9 | 27 | 0 | 9 | 0 | 0 |
| 2 | 16 | 32 | 197.6 | 110 | 19 | 566 | 0 | 0 |
| 2 | 16 | 64 | 215.9 | 87 | 108 | 1769 | 34880 | 260 |
| 2 | 16 | 128 | 283.3 | 73 | 0 | 78 | 0 | 0 |
| 2 | 16 | 256 | 210.7 | 77 | 0 | 11 | 0 | 0 |

Neither run lost audio at one or four instances. The eight-instance loss moved
from 256 to 128 frames. Sixteen instances lost audio at 64 frames on the
second run. The workload is sensitive to scheduling. These samples do not
establish a safe track count. Keep the current default latency. For dropouts,
test the optional extra block and repeat in the intended host with real
projects and an audio interface. Capture the diagnostic report before restart.
