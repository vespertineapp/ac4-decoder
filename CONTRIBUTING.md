# Contributing

A useful change starts with a small bitstream and a prediction. For a routing
change, put a different signal in each input. For a transform change, compute
a few samples directly. Add a failing case and keep it with the fix.

## Independence

Work from the published ETSI texts, their numeric attachments and general
signal-processing knowledge. Do not open, search, copy, disassemble or adapt
another AC-4 decoder, a patch to one, or vendor software or documentation.
This includes code installed on your own machine. Never use a decoder as a
source of tables.

Write down the clause, edition, page and reasoning in
[PROVENANCE](docs/PROVENANCE.md). Check formulas against the rendered PDF.
When editions disagree, show the alternatives and derive the choice. Once a
stage has its own known-answer test, existing output may be compared as a
black box. Keep any fitted gains, delays and permutations in the measurement
code. A closer numerical match alone cannot justify a change.

Keep media, PCM, ETSI publications, generated data and private paths out of
commits and reports. Share the recipe, the input digest, the expected numbers
and enough detail to repeat the comparison.

## Local checks

Use C++20, CMake 3.20 or later and Python 3.10 or later. The default suite
runs offline. An optional table directory adds generated spectral, rendering
and playback tests. See [building and testing](docs/build.md) for the
commands, sanitizers, fuzz targets and optional recordings.

Keep exceptions behind the C boundary. Validate lengths before allocating,
limit loops by the validated extent, and test truncation, invalid combinations
and repeated reads. Preserve enum values and struct layout. Update the C
reference and Swift tests with any public change. Keep I/O, locks and
allocation off the prepared transfer path.

Contributions are under GPL-3.0-or-later. Include the test result, affected
formats and remaining uncertainty in the change description.
