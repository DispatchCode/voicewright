# Voicewright

The words this project uses for a voice, for what is measured in it, and for how that is
judged. Use them in code, in the interface and in discussions.

## Language

### The voice

**Pitch**:
How fast the vocal folds vibrate, in hertz.
_Avoid_: Tone, height, note (a note is only another way to write a pitch)

**Formant**:
A resonance of the vocal tract, numbered from the lowest: F1, F2, F3.

**Resonance**:
How large a voice sounds, given in centimeters of apparent vocal tract. It is acoustic,
not anatomical, and changes with training.
_Avoid_: Size, tract length, placement

**Smaller voice**, **larger voice**:
A voice whose **Resonance** has fewer, or more, centimeters.
_Avoid_: Brighter, darker, higher or lower resonance

**Weight**:
How heavy or light a voice sounds, in decibels; more is lighter. It has no **Zone**.
_Avoid_: Thickness, strength, volume

### Time

**Measurement**:
What is known about the voice at one instant.
_Avoid_: Sample (that is audio), frame

**Voice**, as an amount:
Time with a **Pitch**, leaving out pauses and unvoiced consonants. "8 seconds of voice"
takes longer than 8 seconds to say.
_Avoid_: Speech, recording time

**Phrase**:
A stretch of speech between two pauses.
_Avoid_: Sentence, utterance

**Session**:
Everything measured since the program started or since the last new session.
_Avoid_: Recording (nothing is recorded), take

**Recent voice**:
The last 4 seconds of **Voice**. It shows the effect of what the user is trying now, and
is never used to assign a **Zone**.

**History**:
The past microphone **Sessions**, a few numbers each.

### Judging

**Average**:
The typical value of adult men, or of adult women, measured with this program. It
describes a group; it is neither a limit nor a goal.
_Avoid_: Norm, normal, ideal

**Zone**:
Where a **Session** falls between the two **Averages**: masculine, ambiguous or
feminine. **Pitch** and **Resonance** each have their own. It describes a sound, never a
person.
_Avoid_: Gender, result, grade

**Target range**:
The **Pitch** the user is aiming for. Chosen by the user, not by the program.
_Avoid_: Correct range, normal range

**Drift**:
A stretch in which the voice leaves what the user is aiming for, in **Pitch** or in
**Resonance**.
_Avoid_: Error, mistake, failure

**Reference**:
The user's own voice at a moment they chose, to compare later **Sessions** with.
_Avoid_: Baseline, target, model voice

**Normal variation**:
How much two readings by the same person differ when nothing has changed. A smaller
difference is not progress.
_Avoid_: Tolerance, noise

**Voice model**:
The optional neural network that judges the voice as a whole.
_Avoid_: AI, plugin, classifier

**Score**:
What the **Voice model** gives: above 0 it hears a feminine voice, below 0 a masculine
one. Only the **Voice model** gives scores.
_Avoid_: Percentage, probability, femininity
