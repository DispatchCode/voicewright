# Audio never leaves memory

The program never writes the user's voice to disk and never sends it anywhere; it keeps
only a few numbers for each session. People train their voice in private, often before
anyone knows, and a forgotten recording can do real harm.

## Consequences

- No playback of past sessions and no online analysis, however useful.
- The network is used only when the user asks to download the voice model.
- Error reports and test material cannot come from users' voices.
