# Raspberry Pi and RetroPie validation

## First visit to the cabinet

The test cabinet is a Raspberry Pi 5 Model B running aarch64 Debian 12. It uses RetroPie runcommand with a dedicated X11 session for OutFox. The two attached L-TEK Dance Pad PRO controllers expose independent buttons and distinct USB paths.

Build under the dedicated port directory with Cargo and its own SDL3 installation if needed. Run `bash ports/retropie/install.sh /path/to/dancing-ninja` once `build/dancing-ninja` exists beneath that directory. The installer registers the `dancing-ninja` runcommand entry and launcher. The launcher reads the existing OutFox song tree by default and writes settings, library cache, and `last-run.log` to the port’s `data` directory. Set `DANCING_NINJA_SONGS` to use a different pack root. [RetroPie port module example](https://github.com/RetroPie/RetroPie-Setup/blob/master/scriptmodules/ports/sdlpop.sh)

When upgrading a preview, rebuild and rerun the installer with your existing port directory to keep its `data` folder in use.

To add the overlapping DDR release listings to that shared library, copy `packs/ddr-arcade/ddr-arcade.dancing-ninja-pointers.tsv` into the configured Songs directory and relaunch Dancing Ninja. The launcher indexes the same song and chart files on disk. [Pointer overlay coverage](../packs/ddr-arcade/README.md)

Launch **Dancing Ninja** from **Ports**. Restart EmulationStation from its menu if it has yet to pick up the new entry. Open **Settings → Pad test** or press **F4**. Test each direction and the Left+Right and Up+Down pairs on each pad. Each green button should flash **START RECEIVED** on its pad's card. Press **1** or **2** to bind directions manually. The red button or **Esc** backs out of the test. Choose **Play**, browse to a song, and press green on the second pad to join. Check that both green buttons must confirm at the ready screen. Red opens each pad's quick menu from song select. Confirm that Home → Quit restores the RetroPie frontend.

Saved Linux mappings use the USB port alias when one is available. For the two identical L-TEKs, label the left and right USB ports when first mapping the pads. Reconnect each side to its assigned port in either order after storage. A missing pad keeps its slot available for that port until it reconnects.

Use **Settings → Controls** to change an individual keyboard or controller binding. If the USB controllers show up backwards, open **Settings → Pad test** and choose **Swap pads**. Hold Start or click the button with a mouse. The swap takes effect immediately and saves both controller assignments for the next launch. Tap Start to check which side receives it.

With the TV audio route active, open **Settings → Audio calibration**. After four count-in clicks, alternate Left and Right on the clicks for 20 seconds. Then open **Settings → Song Sync** and choose a song and Single chart to refine the offset using the opening 30 seconds. The result screen shows the offset and sample count for either pass.

## Prototype baseline

The November 28 prototype completed the Beginner chart for “Hello Kitty” from the Chewi pop and R&B pack on macOS and on the Pi. The chart has 57 step events and eight holds. The Mac used Metal and CoreAudio. A clean full run passed 114 timestamped synthetic key edges through the keyboard handler and uploaded 2,785 frames from the original AVI. The Pi test used a virtual X11 display and dummy audio, and SDL opened both actual USB pads. Physical pad presses, HDMI playback, and display/audio calibration remain for the cabinet session.

## X11 frame pacing on the cabinet

The live “A Thousand Miles” run averaged about 3 FPS, with an 869 ms P99 frame interval. The render thread was blocked in Mesa’s GLX swap path. With Mesa’s vblank wait disabled, the app pacing frames at 60 Hz, and the RetroPie frontend paused during the standalone session, a 12-second probe using the same video on the 1080p TV rendered 721 frames. Its P99 interval was 17.6 ms and its maximum was 18.3 ms. HDMI audio was open at zero gain. The probe covers the opening of the video.

The launcher enables this cabinet-specific workaround when `disable-x11-vsync` exists in `DANCING_NINJA_DATA_DIR`. The marker controls only Dancing Ninja’s X11 launch. The app also honors SDL’s standard `SDL_RENDER_VSYNC` setting when launched directly. The software limiter targets 60 Hz with vsync disabled.

The gameplay HUD reports app frame submissions and background video uploads separately. The launcher records five-second `frame_window` entries in `data/last-run.log`, including worst frame interval, decoder progress, queue depth, discarded frames, and the time spent in each render and update phase. Compare opening and closing windows when diagnosing gradual drops. The figures measure app and decoder cadence. Physical display cadence needs its own measurement.

A full muted cabinet run of “A Thousand Miles” on Easy rendered 8,620 samples over 143.7 seconds with a 17.4 ms P99 and a 22.5 ms maximum. The window ending at 140 seconds showed 60 game frames and 30 video uploads per second. The board reported no throttling. This run did not reproduce the visually reported slowdown.

A later live playthrough of the same song logged 8,620 samples with a 17.6 ms P99, 21.9 ms maximum, and zero intervals above 33.4 ms. The closing windows held at 60 game submissions and 30 video uploads per second.

The multiplayer update completed an original video-backed fixture on macOS and on the Pi in Solo, Versus, Doubles, and Couples. Versus used Beginner and Easy simultaneously. Each player reached the expected maximum EX. The Pi used dummy audio and video drivers and detected both physical L-TEK pads. Virtual L-TEK devices verified Start and Back event routing separately.

## Measurements

Start at native 1080p and 60 Hz with the same display mode and audio output across runs. Capture at least three minutes of steady gameplay after a warm-up in each test. Run the original click-track chart with one pad, then two. Use a reproducible eight-lane stress chart with holds, overlapping sprites, and background video. Test a static background, 720p video, and representative pack videos at native resolution, including H.264. Record codec, resolution, frame rate, renderer, OS, cooling/throttling, and device settings. Repeat cold and warm pack scans once import is available.

| Metric | Initial Pi 5 target |
| --- | --- |
| Presented frame intervals | At 60 Hz, P99 within 20 ms and no interval above 33.4 ms in the standard video fixture. Log missed refreshes and measure actual presentation where possible. |
| Audio underruns | Zero during a standard song. Overloading video should degrade video first. |
| Audio/video clock | With an external measurement, calibrated click and flash within one refresh of each other for the standard fixture, with no accumulating drift over the run. |
| Judgment stability | Identical replays with video enabled, disabled, and overloaded. Log event delivery delay and verify opposite-direction jumps and two-pad binding on hardware. |
| Pad-to-screen feedback | Measure median and tail latency from a repeatable physical input to visible step feedback. Compare video on and off and record the same baseline in OutFox if available. |
| Older board | Try Pi 4 and then a Pi 3-class board with static art first. Use the same playfield and timing targets with media settings documented for each board. |

These are prototype targets. Report the measured distribution and test conditions, and distinguish application estimates from external measurements. Use audio loopback or a microphone for the click and a camera or photodiode for the display. For latency attribution, use repeatable input when available and record the interface that fires it.

## Browser comparison

To evaluate a web wrapper, run an equivalent synthetic eight-lane test with the same sprites, video, audio fixture, and input workload in a browser or representative wrapper. Use the same display mode on the Pi and record the browser’s compositor and acceleration state. Log presentation, audio timestamp estimates, and controller behavior with actual pads, including simultaneous opposites.

Native SDL3 is the default for the first prototype. Keep the web path open for the portal, demo, or a client if a comparable workload meets the cabinet targets. [Web Audio output timestamps](https://www.w3.org/TR/webaudio/#dom-audiocontext-getoutputtimestamp)
