# Follow one frame from file to speakers

Imagine a 25 fps programme with two languages. You want the French mix
in 5.1, starting ten seconds in. That request fixes a presentation, a
speaker order and an output time. It still leaves the decoder to discover
which bytes contain the sound and how much of the past it needs.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/path-dark.svg">
  <img src="images/path-light.svg" alt="Four stages from framing through presentation routing and signal reconstruction to speaker placement and output timing.">
</picture>

## 1 · Find the audio units

A raw stream carries a sync word, a size and sometimes a checksum. MP4
gets the boundaries from its sample tables. In a transport stream,
packets for a selected PID have to be put back together before those
sync words become useful. Each route ends at a raw AC-4 frame.

Start in [frame.cpp](../src/frame.cpp). The header carries two numbers
that matter later, the frame rate index and sequence counter. At 25 fps
and 48 kHz, each frame occupies 1,920 output sample times. At 30,000/1,001
fps, five frames occupy 8,008. Rounding the average to an integer on each
frame would move the audio away from the video. The counter gives the
phase in the five-frame pattern.

## 2 · Follow the presentation

The table of contents describes a small graph. A **presentation** points
to groups. A **group** can carry language and role information. Its audio
elements refer to substreams with bounded byte ranges. Two languages can
share the same music and effects while choosing different dialogue.
Decoding every substream and adding it together could play both voices.

Try `ac4 info programme.mp4 --json`. Take one entry in `presentations`,
follow its `groups` indices and inspect the audio kinds there. A group
may contain channels, direct objects or an A-JOC downmix with parameters
for recovering objects. An MP4 description can help explain the choice.
The per-frame routing still comes from the bitstream.

Read [toc.cpp](../src/toc.cpp) for that graph and
[payload.cpp](../src/payload.cpp) for the boundaries.

## 3 · Turn numbers into overlapping waves

In the transform path the payload describes groups of frequency bins.
Scale factors set their levels. Joint stereo can describe what two
channels share and the smaller difference between them. The decoder
restores pairs before placing the grouped coefficients back in their
individual windows.

In [synthesis.cpp](../src/synthesis.cpp) an inverse modified discrete
cosine transform produces a window longer than the step to the next one.
The right half of one window meets the left half of the next. The
weights and signs allow the unwanted mirror terms to cancel. Short
windows can follow a transient. When sizes change, the two tapers still
have to meet at exactly the same sample.

A useful check is a single nonzero coefficient. Its expected wave can
be computed directly as a cosine times the taper. That small test can
expose a wrong sign, an extra factor of two or a one-sample shift before
a complete recording enters the picture.

## 4 · Rebuild the upper bands

A quadrature mirror filter bank (QMF) organizes the signal into complex
bands that evolve in time. A-SPX can reconstruct high-frequency detail
from lower bands, with controls for energy, tones and noise. A-CPL can
recover relationships between channels using mixing parameters and
decorrelated signals. Each stage keeps history.

Consider the level of a copied band. A complex value of 3 + 4i carries
power 25. Two identical slots have mean power 25 too. If one envelope
unit spans both slots, dividing their sum by the number of envelope
units gives 50. The decoder counts the samples it summed. That choice
has an audible-scale consequence even though the ambiguity fits in a
single denominator. The [derivation](PROVENANCE.md#a-spx-envelope-power-revised-reading)
and [implementation](../src/extend.cpp) show how it affects gain.

## 5 · Give each signal a place

For a channel presentation the destination follows the speaker identity.
Object metadata instead describes updates to a scene. For direct objects
the encoded signals are available individually. A-JOC reconstructs them
from a smaller set of downmix signals before placement. Beds can stay
anchored while a dynamic signal moves through the room.

A moving point changes the desired gain at several speakers. The renderer
computes a destination vector, then advances **one shared ramp per sample**.
If the next update interrupts a ramp, it starts at the gains reached so far.
Counting once per speaker would make a move run faster in a larger room.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/motion-dark.svg">
  <img src="images/motion-light.svg" alt="Halfway through a transfer, linear gain puts 0.5 on each speaker and linear power puts about 0.707 on each.">
</picture>

For a complete handoff between two speakers, halfway through a linear
gain ramp the sum of squared gains is 0.5. With linear power it stays at
1. These are electrical gains. A listener's level also depends on phase,
speaker positions and the room. See [scene.cpp](../src/scene.cpp) and
[the measured move](measurements.md#one-moving-signal).

## 6 · Put the result on the output clock

For our 25 fps example, synthesis works on 2,048 samples per frame.
That makes 51,200 internal samples per second. A 15/16 conversion
produces 48,000. [resample.cpp](../src/resample.cpp) keeps the preceding
samples for a windowed filter. A native frame rate of 48,000/2,048
needs no such conversion. This distinction gives us a
[control experiment](measurements.md#one-response-across-programmes).

Ten seconds in, the player requests sample frame 480,000. Finding the
corresponding packet is a lookup. Reconstructing the preceding overlap,
prediction, filters and gain history may take much longer. An independent
frame permits a decoder to enter the syntax. It makes no promise that
all those memories would have been zero during continuous playback.

[The player guide](integration.md#seek-on-the-sample-clock) shows the
choice between exact replay and an explicitly approximate preview. For
the detailed reasoning, continue to [sources and interpretation](PROVENANCE.md).
