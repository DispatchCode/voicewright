# The whole analysis works at 11 kHz

Everything is converted to 11 kHz before being measured. The 5.5 kHz of bandwidth this
leaves is the usual ceiling for formants in adult female voices, with the matching
order of the prediction model. The conversion is done by the program, because those of
operating systems can be poor enough to move the formants.

## Consequences

- Better microphones do not give better formants, and that is expected.
- The averages depend on it: see [0004](0004-averages-measured-with-this-program.md).
- The voice model needs more bandwidth and has its own stream at 16 kHz.
