# Voicewright

> **Note**
> This code is entirely (or almost) generated with an LLM.

A small desktop program that shows what your voice is doing while you speak:
pitch, resonance, vocal weight, and the moments when you slip out of the range
you are aiming for. It was written for voice training.

Everything runs on your computer. Audio is analyzed in memory and never saved
or sent anywhere. The only things kept are a few numbers per session. The network
is used for one thing only, and only if you ask: downloading the optional
[voice model](#optional-voice-model).

![Voicewright analyzing a recording](docs/screenshot.png)

## Build

You need:

- CMake 3.18 or later
- git, which CMake uses to download raylib and miniaudio
- a C11 compiler, plus a C++ compiler: no C++ is compiled, but raylib's build
  scripts ask for one
- on Linux, the development files of OpenGL, X11, Xrandr, Xinerama, Xcursor and Xi;
  package names vary between distributions

Nothing is needed at build time for sound: the system's audio library is found when
the program runs. The same goes for curl, which downloads the optional voice model.

```sh
cmake -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

The programs end up in `bin`, everything else in `build`.

## Use

```sh
bin/voicewright               # listen to the default microphone
bin/voicewright voice.wav     # play through a WAV, MP3 or FLAC file, silently
bin/voicewright-csv voice.wav > voice.csv   # no window: measurements and a summary
```

For other formats, convert first: `ffmpeg -i voice.m4a voice.wav`.

| Key or gesture | What it does |
|---|---|
| Space | Pause or resume |
| R | End this session, add it to the history and start a new one. Also goes back to the microphone after a file, or reconnects it |
| F | Save the current voice as your reference |
| E | Export the session as CSV to the current folder |
| Tab | Switch between the map, the formants, the history and the voice model |
| Drag the edges of the green band | Change the target pitch range |
| Drag the gap between two sections | Resize them; double click for the original size |
| + and -, or the A+ and A- buttons | Larger or smaller text; 0 goes back to 100% |
| Drop a file on the window | Analyze it |

In the pitch and formant plots the vertical lines move with your voice: a strong one
every second, a faint one every 0.2 seconds. The clock shows the length of the
session, which stops while paused.

The sizes are remembered in `voicewright_layout.txt`. If the text is too large for the side
panel, scroll it with the wheel.

### Tracking progress

Read the same text for about 30 seconds and press F. That voice becomes your
reference, stored in `voicewright_reference.txt`. From then on the panel shows how
far you are from it, or "≈ ref." when the change is too small to mean anything
(under 0.7 cm or 11 Hz).

Microphone sessions with at least 8 seconds of actual voice are added to the
history when you press R or close the window. The History tab plots the last 60.
The shaded bands show how much two readings by the same person normally differ:
a single dot outside them is worth a look, several in a row are a real change.
Point at a dot to see its date and values.

![The history plot, with made-up data](docs/history.png)

The history is a plain CSV file, `voicewright_history.csv`. The program only ever
adds lines to it, so you can delete a bad session with any text editor. Files
opened from disk are not added, because they would get the wrong date.

These files sit next to the executable, so keep it in a folder you can write to.

### Optional voice model

A neural network that listens to the voice as a whole and says how feminine or
masculine it sounds, on one scale. The program works the same without it, and
nothing is downloaded until you ask. The Voice model tab shows where you are:

| State | What you can do |
|---|---|
| Not downloaded | Download it (62 MB) |
| Downloaded, not installed | Install it, or delete the files |
| Installed | Uninstall it: the files stay, so installing again needs no download |

![The voice model, installed](docs/model.png)

Once installed, it adds a gauge to the acoustic profile. It gives one score for each
second of speech or so, and the gauge shows the median once there are 8.

The files are kept next to the executable, in `voice-model-not-installed` or
`voice-model`: the name of the folder is all that tells one state from the other. The
program checks that they are intact every time it loads them.

Without curl, create `voice-model-not-installed` yourself and put these two files in it:

- <https://github.com/ina-foss/inaSpeechSegmenter/releases/download/interspeech23/final.onnx>
- <https://github.com/ina-foss/inaSpeechSegmenter/releases/download/interspeech23/interspeech2023_all.hdf5>

## What it measures

**Pitch (F0)** is how fast the vocal folds vibrate, in hertz.

**Resonance** is how large the voice sounds. The program turns the formants into
an apparent vocal tract length in centimeters: shorter means a smaller voice.
This is acoustic, not anatomical, so it changes with training.

**Weight** is how heavy or light the voice sounds: the buzz you hear in a thick,
firmly closed voice and miss in a light one. In decibels, higher is lighter. It
cannot tell a light voice from a breathy one, so a higher number is not always a
better one.

**Pitch and resonance zones** (masculine, ambiguous, feminine) show where each of
the two falls between the averages of male and female speakers. They are kept
apart on purpose. Raising pitch alone does not make a voice sound feminine, and a
combined score would hide that.

On the scales, the two thin lines are the male and female averages and the lighter
stretch between them is the ambiguous zone. The green block follows the last 4 seconds
of voice, so it answers to what you try. It also moves with the words you say, often by
half a centimeter for resonance: watch where it settles, not every jump. The white line
is the whole session, and it is the one that decides the zone.

Weight has no zone. It is repeatable for one person, which makes it useful for
practice, but between people it overlaps too much to label.

**Voice model score** (optional): below 0 the network hears a masculine voice, above
0 a feminine one. The 8 men tested scored from -6.7 to -2.4, the 8 women from 5.8 to 8.2.
It reacts to both pitch and resonance, but cannot say which one to work on. That
is what the other gauges are for. It is not a percentage of femininity, and a voice
that already scores like the women's will not learn much from it.

None of this says how listeners hear you, and certainly not who you are.
Intonation, articulation and word choice matter too and are not measured.

**Drifts** are the moments when the voice leaves the target:

- Pitch: at least 0.2 seconds below the green band. The panel also says in which
  part of the phrase this happens most. A drop at the end of a sentence is
  normal in many languages, Italian and English included.
- Resonance: 5 seconds of voice above the limit, which is your reference plus
  0.7 cm, or 16.5 cm if you have not saved one.

## How it works

```
microphone or file
      |  audio.c       mono, 11 kHz
      v
  analyzer.c           50 ms window, every 10 ms
      |-- dsp.c        level, pitch, formants, weight
      |-- resonance.c  formants -> vocal tract length
      v
  session.c            all measurements, plus histograms
      |-- profile.c    zones
      |-- drift.c      drifts
      |-- reference.c  personal reference
      |-- layout.c     sizes of the sections and of the text
      |-- history.c    past sessions
      |-- model/       optional voice model, in the background
      v
  ui.c                 sections, keys and buttons
      |-- plots.c      pitch, map and formants
      |-- trend.c      history plot
      |-- model_tab.c  voice model: download, install, remove
      |-- panel.c      the numbers
      `-- draw.c       colors, fonts, text
```

`main.c` ties these together. Nothing above the last block knows that a window
exists, which is why the tests and `voicewright-csv` run without one.

### Sample rate

The whole program works at 11 kHz. That leaves 5.5 kHz of bandwidth, the usual
ceiling for measuring formants in adult female voices, and keeps the analysis
cheap: an hour of audio takes about 15 seconds. The microphone is captured at
48 kHz and converted by the program, because the converters built into operating
systems can be poor enough to move the formants.

### Pitch

Pitch uses the YIN algorithm. It slides the signal over itself and looks for the
delay at which it best matches. That delay is the period, and its inverse is the
pitch.

Two details matter in practice. The signal is low-passed at 900 Hz first,
otherwise bright voices look noisy. And because two periods match as well as one,
the program takes the shortest delay that is nearly as good as the best. This is
what prevents jumps of an octave.

Once a voice has started, weaker evidence is enough to follow it, as long as the
pitch stays close to the previous one. Without this, breathy or soft moments would
leave holes in the middle of a sentence.

### Formants

Formants are the resonances of the vocal tract. A linear prediction model
(Burg's method, order 10) describes each window as a filter with five
resonances; the roots of its polynomial give their frequencies. The program keeps
the first three.

### Resonance

Formants depend on the size of the voice, but also on the vowel being spoken.
Separating the two is the hard part, and each simple method fails in its own way:

- Measuring the spacing between formants treats the vocal tract as a plain tube.
  It works, but "ee" always comes out smaller than "oo".
- Comparing the formants with average Italian vowels removes that effect. It
  works on clear vowels, but overcorrects in connected speech, where vowels are
  blurred.

The program uses the geometric mean of the two, which was more reliable than
either on real sentences. The vowel still has some influence, which is why
resonance is only judged over several seconds.

### Weight

Thick vocal folds that close firmly make the second harmonic strong compared with
the first; light contact does the opposite. The program measures the difference
after removing the boost that the first two formants give to each harmonic, a
standard measure called H1*-H2*. When the first formant sits too close to the
second harmonic the correction is unreliable, so those vowels are skipped.

### Silence and background noise

A frame counts as voice only if it is well above the background and not too far
below the recent peak. Both are tracked continuously, so microphone gain does not
matter and a steady hum does not pass for a voice during pauses.

### Speed

Medians and percentiles come from histograms that are updated as measurements
arrive, so showing them costs the same after a minute or after two hours.

### Voice model

The network is a ResNet-101 trained to tell speakers apart (VBx), followed by a small
classifier trained on gender (inaSpeechSegmenter). Both are used as published.

There is no machine learning library behind it. The network is made of two kinds of
convolution and little else, so `model/voicenet.c` runs it directly, with results
equal to ONNX Runtime's to three decimals. This keeps the add-on to two data files
that work on every system, instead of a library for each.

| File in `src/model` | What it does |
|---|---|
| `voice_model.c` | States, download, installation, when to run |
| `voicenet.c` | Reads the weights and runs the network |
| `fbank.c` | Spectrogram the network expects as input |
| `sha256.c` | Checks that the files are the right ones |
| `platform.c` | Threads, processes and folders on each system |

The model needs sound up to 7.6 kHz, more than the 11 kHz sample rate allows, so
`audio.c` provides a second stream at 16 kHz just for it. A score takes about 0.2
seconds of one processor core, or 0.4 on processors without AVX2.

## How accurate it is

Checked on 160 read sentences by 16 American English speakers, 8 women and 8 men
(the TIMIT sample distributed with NLTK), against its phoneme labels and against
[Praat](https://www.praat.org):

| Check | Result |
|---|---|
| Vowel frames where a pitch is found | 91% (Praat: 93%) |
| The same, with loud room noise (10 dB below the voice) | 77%, no sentence mostly lost |
| Unvoiced sounds or silence mistaken for voice | 7.9% (Praat: 2.5%) |
| Median pitch difference from Praat | 1.3% |
| Pitch errors above 20% | 1.6% |
| Resonance zone from 5 sentences, speaker left out of the averages | 80% right, 15% ambiguous, 5% opposite |
| Pitch zone, same conditions | 100% right |

How much two readings of different texts by the same person differ, in 95% of
cases, with 8 seconds of voice each:

| Pitch | Resonance | Weight |
|---|---|---|
| 9 Hz (11 Hz among the women) | 0.7 cm | 1.5 dB |

A harder test: the recordings of the 8 men were altered to raise their pitch to
200 Hz. With resonance untouched, both zones came out feminine for none of them.
With the formants raised by 15% as well, for 7 out of 8.

The voice model, on the same 16 speakers (median score, voice in real time):

| Check | Result |
|---|---|
| Speakers on the right side of 0 | 16 out of 16 |
| Difference between two readings by the same person, in 95% of cases | 1.5 points |
| Male voices raised to 210 Hz, resonance untouched: heard as feminine | 58% of the time |
| The same, with formants raised by 20% | 100% of the time |

What this does not cover:

- Pitch above 500 Hz is out of range and shows up an octave too low.
- Labeled Italian speech and transgender voices have not been tested. The authors of
  the voice model checked it against listeners, but on French.
- The male and female averages come from those same 16 speakers.
- The bounds of the ambiguous zone are a convention, not the result of listening
  tests.

## Changing things

| To change | Look at |
|---|---|
| Default target range | `profile.h` |
| What counts as normal variation | margins in `reference.c` |
| Reference averages and zone bounds | `profile.c`, `profile.h` |
| What counts as a drift | top of `drift.c`, `drift_limits()` |
| Pitch detector strictness | `YIN_THRESHOLD` in `dsp.c` |
| Colors | top of `draw.c` |

The tests feed synthetic voices with a known answer through the same code.

To contribute, start from [CONTRIBUTING.md](CONTRIBUTING.md). The terms used in the project
are in [GLOSSARY.md](GLOSSARY.md), the reasons behind its main choices in
[docs/adr](docs/adr).

## Further reading

- Emma Reccia, a trans voice teacher, on [resonance](https://www.transformalavoce.com/2023/03/26/la_risonanza/),
  [weight](https://www.transformalavoce.com/2023/03/24/cose-il-peso-della-voce/) and
  [the role of pitch](https://www.transformalavoce.com/2023/03/21/il-ruolo-dellaltezza-della-voce-nella-femminilizzazione-e-mascolinizzazione/)
  (in Italian)
- J. Hillenbrand and M. Clark (2009), *The role of f0 and formant frequencies in
  distinguishing the voices of men and women*
- V. Skuk and S. Schweinberger (2014), *Influences of fundamental frequency, formant
  frequencies, aperiodicity, and spectrum level on the perception of voice gender*

## License

GPL-2.0-only. See [LICENSE](LICENSE).

## Credits

- [raylib](https://github.com/raysan5/raylib) (zlib license)
- [miniaudio](https://github.com/mackron/miniaudio) (public domain or MIT-0)
- DejaVu Sans, reduced to the characters in use (`assets/LICENSE-DejaVu.txt`)
- Italian vowel averages: P. Cosi, F. Ferrero, K. Vagges, *Rappresentazioni
  acustiche e uditive delle vocali italiane*, 1995
- Optional voice model, downloaded from its authors and not included here:
  [inaSpeechSegmenter](https://github.com/ina-foss/inaSpeechSegmenter) (INA, MIT), built on
  [VBx](https://github.com/BUTSpeechFIT/VBx) (Brno University of Technology, Apache-2.0)
