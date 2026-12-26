# The voice model is optional and runs without a library

The voice model adds something the measurements cannot give, but it weighs 62 MB and not
everyone needs it. It is downloaded only on request, as two data files, and the few
operations it needs are written in C in `src/model`.

## Considered Options

- ONNX Runtime: faster, but it adds a 27 MB library, different on each system, to a
  program of 2 MB.
- Shipping the files with the program: a large repository for a part many will not use.
- The other model by the same authors: slightly better figures in their study, but in our
  tests it followed pitch almost alone.

## Consequences

Only this network can run. Another one with different operations needs new code.
