# Warrior Audio Samplers

Two accessible sample playback modules for VCV Rack (Warrior
Audio Labs), built RackAccess-first for blind VoiceOver users:

- **Drum Sampler** — 8-slot drum sampler with per-slot
  triggers, pitch, decay, choke, stretch, and outputs, plus
  stereo mix outputs.
- **Melody Sampler** — 8-slot polyphonic melodic sampler with
  per-slot pitch/gate inputs, pitch tracking, loop/crossfade/
  reverse start-end control, and per-slot ADSR voices.

Both modules use standard VCV widgets with clear spoken names
and real-world units throughout.

## Building

    make dist

Requires the VCV Rack SDK 2 (this project's Makefile defaults
to `deps/sdk/Rack-SDK`; override with `RACK_DIR`). GPL-3.0-or-later.
