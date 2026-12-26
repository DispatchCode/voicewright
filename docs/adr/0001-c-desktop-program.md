# A desktop program in C

Voicewright is written in C11 and draws its own window with raylib, with miniaudio for
sound. It must react while the user is speaking, start at once and be a single small
executable that works without a network. Another language is welcome for a part where it
is clearly better, not for its own sake.

## Considered Options

- A web page: simple to distribute, but browsers process the microphone's signal by
  default, not all in the same way, and it would weaken the promise of
  [0002](0002-audio-never-leaves-memory.md).
- Rust: safer, with the same performance, and the first choice if a part ever needs more
  than C offers. For a program of this size it did not justify a second toolchain next to
  the C libraries.
