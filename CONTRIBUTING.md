# Contributing

These rules apply to every change, whoever or whatever writes it. They describe how the
project already works; the reasons are in [`docs/adr`](docs/adr), and the words in
[`GLOSSARY.md`](GLOSSARY.md).

## What Voicewright is for

It helps people train their voice, many of them trans, on their own and in private. From
this follow four rules that no feature is worth breaking:

1. **The voice stays private.** Audio is never saved or sent. The network is used only
   for a download the user asked for.
2. **No misleading numbers.** A wrong number does more harm here than a missing one. If
   there is not enough voice, or a measure is not reliable, show nothing.
3. **It describes sounds, not people.** The interface never tells users what they are,
   what they should sound like, or that they failed.
4. **It has to work.** Something that works on most days does not go in.

## Before writing code

Small fixes can go straight to a pull request. For anything else, open an issue first and
settle the questions there:

- **Facts are looked up, not asked.** Read the code, the glossary and the decisions.
  Measure what can be measured.
- **Decisions belong to the maintainer.** List the open ones, each with the answer you
  recommend and why. Start when none is left.
- **Name things with the glossary.** If a word is missing or used differently, settle it
  first.

This is the method of [grill-with-docs](https://www.aihero.dev/grill-with-docs). If you
work with an AI agent, that skill can lead the conversation; without one, the questions
are the same.

## Code

- C11, without compiler extensions unless there is a portable alternative next to them.
  Another language only for a part where it is clearly better, after a decision.
- Written to be read by a person. Short functions that do one thing, full names, units in
  the names (`tract_cm`, `level_db`). Comments say why, not what.
- Refactor as you go. A change should leave the files it touches simpler or as simple as
  before: no duplicated logic, unused code or options nobody asked for.
- Fast enough to go unnoticed. What runs on every frame must not cost more as the session
  gets longer, and the audio thread never waits.
- The analysis does not know that a window exists: `voice_core` depends on nothing but the
  C library.
- A new dependency needs a decision. It must save much more than it costs, and its license
  must be compatible with GPL-2.0-only.
- `CMakeLists.txt` contains only what is needed. Programs end up in `bin`.
- Every source file starts with `/* SPDX-License-Identifier: GPL-2.0-only */`.

## Text

Everything in the repository is in English: code, comments, interface, documentation and
commit messages. Write plainly. Say what something does and where it stops, without
praise, slogans or filler. In the README, list requirements in general terms rather than
as commands for one distribution.

## Measurements

A new measure, or a change to an existing one, needs evidence from real voices, not only
from synthetic ones:

- it gives similar values when the same person reads different texts;
- it moves when the voice changes in the way it claims to follow;
- if it labels voices, how often it is wrong is known and written in the README.

A measure that fails the last test can be shown, but without a zone. Weight is an example.

If a change is not meant to alter the measurements, show that it does not: the output of
`voicewright-csv` on the same files must be identical before and after. If it is meant to,
measure the averages, the normal variation and the figures in the README again.

Never put a person's voice in the repository, in an issue or in a screenshot, unless it is
published material whose license allows it.

## Using AI

Code and text written with AI are welcome under the same rules as any other. Whoever opens
the pull request must have understood all of it, must have tried it personally, and says
in the description which parts were written with AI. "The AI did it that way" does not
answer a question in a review.

## Before a pull request

- [ ] The build gives no warnings from our own files.
- [ ] `ctest` passes, and new behavior has a test that would fail without it.
- [ ] `clang-format -i` with the included configuration changes nothing.
- [ ] You ran the program and used what you changed, also when things go wrong: no
      microphone, a read-only folder, a small window, large text.
- [ ] The README matches the program. Screenshots too, if the interface has changed.
- [ ] New terms are in `GLOSSARY.md`.
- [ ] You say what you tested, on which systems, and what you did not test.

GitHub repeats the build, the tests and the formatting check on every pull request. Linux
and Windows with MinGW must pass. Visual Studio and macOS are checked too, but do not block:
if your change breaks them, say so.

One pull request, one change. Executables may be published with a release, always together
with the sources they were built from.

## Recording decisions

Add a file to `docs/adr` only when all three are true: the decision is hard to undo, it
would surprise someone reading the code, and there were real alternatives. A title and a
few sentences are enough: the context, the choice, the reason.

If a pull request goes against an existing decision, say so openly. If it is accepted,
write a new decision that explains the change and delete the old one; git remembers it.

## License of contributions

By contributing you agree that your work is released under GPL-2.0-only, and you confirm
that you have the right to release it.
