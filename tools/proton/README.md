# Proton experimental build

This branch restores the Wine speech observer fix. Disk takes and the cutscene audio helper are independent and off by default. UI behavior is unchanged.

## Build and install

From a checkout prepared per [the upstream build guide](../../docs/building.md), with Visual Studio 2022, generated native headers and the Script Hook RDR2 SDK in place, use a Developer Command Prompt.

```bat
msbuild ReplayProbe.vcxproj /p:Configuration=Release /p:Platform=x64 /m
```

Back up your installed ASI outside the game directory. With the game closed, replace only RedemptionEditor.asi with the one in bin/Release. Use a matching 1.1.0 main-branch installation. Keep your saves and clips backed up and test in Story Mode. Do not load the old ASI alongside this build.

In the existing RedemptionEditor.ini change the existing keys in place.

```ini
ReplayBuffer=0
ManualMaxSeconds=0
RecordCutscenes=1
```

For Steam, prepend these variables to your launch options. Keep existing Proton flags and use only one %command%.

```sh
RE_DISK_MB=3072 RE_CUTSCENE_AUDIO=1 %command%
```

Use F4 to start and stop a manual take. F4 inside the replay buffer and Shift+F4 still use the original ring. Leave the buffer off while testing.

## Disk takes

RE_DISK_MB accepts 32–3072 MiB. The value replaces ManualMaxMB for standalone manual recording. Recording still splits when the size estimate crosses the target, checked at two-second intervals, or the configured time expires. A spool allocation failure restores the ordinary size threshold. Look for DISK_TAKE in the ASI log.

Closed pose chunks go into temporary 32 MiB mappings in ReplayClips. The game keeps the current chunks, indices, world and event data in memory. At stop the save worker writes one ordinary, uncompressed format-4 clip section by section. This needs space for both the spool and the finished clip. Keep at least 8 GiB free for a 3 GiB take, more for multiple takes. Temporary mappings are not a crash recovery format. Avoid removable or network storage.

Disk mode disables automatic background compression and streams all clip saves uncompressed. Plain files up to 4 GiB can be mapped with this mode enabled. Compressed clips retain the upstream limit. Opening a plain clip still validates every section and decodes poses for validation. The original free-memory check remains, so a large clip may need over three times its file size free to open. Leave disk mode enabled to reopen large takes. Older builds and tools may reject them.

## Linux cutscene audio

This is an external capture workaround for newly recorded clips. It does not repair missing game events. With RDR2 producing sound and before pressing F4, identify its sink input and the monitor of that input's output sink.

```bash
pactl list sink-inputs
pactl list short sinks
pactl list short sources
```

Use the RDR2 sink input number, not the sink number. Match its Sink field to the output name, then choose the matching .monitor source. Run from the checkout, replacing all three example arguments.

```bash
python3 tools/proton/cutscene_audio.py "/path/to/ReplayClips" 123 "alsa_output.example.monitor"
```

Requires Python 3, parec and pacat (Ubuntu package pulseaudio-utils). Keep the helper running for recording and playback. It requests only the selected game stream and buffers up to two seconds in memory. Confirm your PulseAudio or PipeWire server isolates the selected stream with a short test before recording anything private. If the server ignores stream selection, use a dedicated game sink. Restart the helper with the new ID if the game stream changes.

The editor publishes cutscene and playback positions in cutscene.clock. The helper saves stereo PCM beside each clip as NAME.rpclip.cutscene.s16le. Keep the pair together, including when renaming. If the name already exists the new audio stays in a separate .pcm.part file. The helper does not manage clip deletion. Audio is the original mix, including any effects in that stream. It may overlap sounds the editor already replays. Use normal-speed preview and OBS with desktop audio. Pausing, scrubbing, settling and internal video export suppress helper playback. No time stretching or built-in export integration. The first and last samples may be offset by monitor latency.

## Validation

1. Record a short gameplay → cutscene → gameplay take. Check the helper prints Saved, then reopen the clip, listen across both boundaries, pause and seek. Check for missing, repeated or doubled dialogue.
2. Record past 1 GiB. Stop normally, wait for save completion and restart. Check for a single clip and seek across the old split point. Inspect disk usage, stutter and memory pressure.
3. Test a throwaway short take with RE_DISK_MB=32 to force rollover. Check both parts and their audio. Restore 3072 afterwards.
4. Remove both environment variables and restore the original settings to disable both experiments. Keep this build and disk mode available to read large files.

## Offline development loop

From the repository root on x86-64 Linux, run the following with Bash, g++ (C++17) and Python 3. The tests use private temporary files and synthetic poses and audio. No game, SDK, sound server or Python packages are needed.

```bash
bash tools/proton/test.sh
```

The default suite compiles the actual pose codec, recording gate, clock writer and section writer. It checks 3,001 frames, two-second keyframe boundaries, 1,000 deterministic seeks and recovery after five bad imports. A sparse hole places pose data beyond the 32-bit file offset boundary. Linux mmap supplies the underlying storage. The test unlinks the file before playback and checks mapping ownership after the track is destroyed. Use a filesystem supporting sparse files for TMPDIR.

Python reads the clock file from the C++ test, including two consecutive takes. It verifies exact audio bytes and gaps with simulated audio packets. Playback tests mock pacat. To iterate on Python alone, use the following command. It skips the C++ clock fixture.

```bash
python3 -B -m unittest discover -s tools/proton -p 'test_*.py' -v -b
```

Optional checks include address and undefined behavior sanitizers, and a full write/read test of one 1,100 MiB section. The latter requires 1,356 MiB free in TMPDIR. If /tmp is in RAM, select a directory on the desired SSD.

```bash
bash tools/proton/test.sh --sanitize
TMPDIR="$HOME" bash tools/proton/test.sh --large
```

These tests cover components and their interfaces. They do not launch Wine, exercise the Win32 mapping pool, load a complete .rpclip, measure PipeWire latency or validate game hooks. Use the in-game checks above after changes to those paths.

## Amethyst override ZIP

In a Visual Studio 2022 Developer Command Prompt with Python 3 and the SDK prepared per the build guide, run these commands from the checkout.

```bat
git submodule update --init external/reshade
python tools/proton/build_amethyst.py
```

The script rebuilds just the ASI with automatic deployment disabled. It checks the x64 DLL header and verifies that bin/Release/RedemptionEditor-Proton-Override.zip contains only RedemptionEditor.asi at its root. To package a binary built elsewhere, use `python3 tools/proton/build_amethyst.py --package-only /path/to/RedemptionEditor.asi`. That option cannot verify which source revision produced the binary.

Keep the matching base editor installed. Import the ZIP into Amethyst for RDR2, make the override win the conflict for RedemptionEditor.asi, and check that only one copy deploys next to RDR2.exe. Disable the override to return to the base ASI. Keep the Linux audio helper in the checkout. The ZIP contains no settings, helper, SDK or editor assets.
