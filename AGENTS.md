# Redemption Editor fork

## Start here

This fork targets RDR2 Story Mode on Linux through Steam/Proton. The goal is to film long takes for editing and OBS capture with continuous camera work, reliable seeking and audible cutscenes. Keep the existing UI and capture-hiding behavior unchanged unless explicitly asked to revisit them.

- Check `git status -sb`, `git remote -v` and recent commits before editing. Preserve local work. The development branch is `feature/continuous-replay` on `mdminniear23/redemption-editor`. Upstream is `rossignolli/redemption-editor`. Check the target explicitly when using gh, which may default to upstream.
- Read [the Proton guide](tools/proton/README.md) for settings, test cases and packaging. See [the upstream build guide](docs/building.md) for native dependencies.
- Treat the handoff below as a snapshot at commit `7b55966`. Check newer commits and local build outputs before assuming the same blockers remain.

## Next milestone

Produce a reproducible x64 ASI build and a verified Amethyst override ZIP. At handoff the offline tests passed, including packaging with a synthetic header. The experimental ASI had not been built or validated in game here. An older working Proton ASI does not demonstrate that these changes work.

On the Linux development machine, first check which build tools, SDK headers, import library and submodules are present. Look for an existing local build recipe before installing anything. The documented compiler path uses Visual Studio 2022 and MSBuild. A Linux cross-build is still unverified. Report missing dependencies precisely. Keep the non-redistributable Script Hook SDK, local settings and capture data out of Git.

## Behavior to preserve

- **Gameplay audio.** The previous Wine fix restored normal dialogue and sound effects. Wine can allocate valid audio objects below 4 GiB. Keep the runtime-specific `AudioHeapLowest()` check in `src/guarded_memory.h` and its callers in `src/audio_observer.cpp` and `src/audio_observer_sounds.cpp`. Preserve Windows defaults, range checks and exception guards.
- **Manual recording.** Upstream stops and restarts at about 900 MiB by default. The prototype raises the threshold and reduces RAM pressure. It still splits. Keep the instant replay ring separate. Both experiments are opt-in.
- **Cutscenes.** The reported failure was silent replay during visually correct cutscenes, with normal audio immediately afterward. The cause remains unconfirmed. The Linux helper captures new audio externally. It cannot restore missing sound from old recordings.

## Code map

- `src/script_recording.cpp` controls manual capture, recording limits, save jobs and recording clock events. `src/record_gate.h` handles cutscene detection, pauses and spans.
- `src/pose_stream.{h,cpp}` and `src/disk_take.h` store closed pose chunks in temporary 32 MiB mapped slabs under ReplayClips. Preserve view ownership through async saves and copy-on-write edits. World state, events and indices still consume RAM. Temporary files do not provide crash recovery.
- `src/clip_file.cpp`, `src/clip_file_internal.h` and `src/stream_sink.h` stream plain format-4 sections with length and FNV checksums. Disk mode disables automatic compression and maps plain clips up to 4 GiB. Compressed limits and the load memory check still apply. Preserve existing clips and the ordinary path with disk mode off.
- `src/cutscene_bridge.h` writes `cutscene.clock`. `script.cpp` gates playback by playhead and cutscene span. `tools/proton/cutscene_audio.py` uses parec and pacat with the selected game stream and a per-clip PCM sidecar. Target normal-speed preview for OBS. Pause, scrubbing and internal export suppress helper playback.

## Development loop

Prefer offline tests before requesting a game launch. Run from the repository root on x86-64 Linux. Add a regression test for each reproducible issue.

```bash
bash tools/proton/test.sh
```

- For disk changes, run `bash tools/proton/test.sh --large` with at least 1,356 MiB free in TMPDIR. The default test uses sparse offsets and the large test writes a real 1,100 MiB section.
- For ownership and codec changes, run `bash tools/proton/test.sh --sanitize`. Report any skipped checks. The offline suite exercises native Linux mappings and synthetic audio. Win32 mappings, full clip loading, game hooks and live latency still need integration testing.
- Keep reports concise. Distinguish source changes, checks actually run, built artifacts and observed in-game results.

## Build and verify

1. Prepare the SDK with generated natives and matching types. Initialize ReShade with `git submodule update --init external/reshade`.
2. In a VS 2022 Developer Command Prompt run `python tools/proton/build_amethyst.py`. It rebuilds `ReplayProbe.vcxproj` without deploying. For an independently verified build, the script also accepts `--package-only /path/to/RedemptionEditor.asi`.
3. Verify `bin/Release/RedemptionEditor-Proton-Override.zip` contains only `RedemptionEditor.asi` at its root. Keep the matching 1.1.0 base install and existing INI. The override must win the ASI conflict in Amethyst. Keep the Linux helper outside the ZIP. Preserve the previous ASI for rollback.
4. For a live test use `ReplayBuffer=0`, `ManualMaxSeconds=0`, `RecordCutscenes=1` and the launch variables `RE_DISK_MB=3072` and `RE_CUTSCENE_AUDIO=1`. Preserve existing launch flags. Follow the Proton guide to select the game stream and start the helper before F4.
5. Verify gameplay → cutscene → gameplay, pause and seek, then save and reopen a take crossing 1 GiB. Check the old split point for discontinuities. Test forced rollover separately with `RE_DISK_MB=32`. Keep real saves and clips backed up.
