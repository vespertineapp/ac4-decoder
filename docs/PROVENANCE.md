# Sources and interpretation

The decoder follows ETSI TS 103 190-1 V1.4.1 (I), TS 103 190-2 V1.3.1 (II)
and TS 103 448 V1.1.1. Page references refer to the printed page numbers.
Where the typography matters, the PDF takes precedence over extracted text.
The numeric data files are generated locally. The implementation is
independent. The reference is an existing decoder, used only as a black box.

Read [the tour](tour.md) for the signal path and [measurements](measurements.md)
for test conditions. This record keeps alternative readings, including rejected
ones. The following decisions govern the current implementation.

* [Complex prediction](#complex-prediction) derives the coefficient sign.
* [High band decisions](#high-band-decisions-and-remaining-ambiguities) traces
  the border, power, envelope, coupling and companding choices.
* [Speaker rendering](#ts-103-448-v111--speaker-renderer) separates the
  metadata clock from the impulse delay. Linear gain is the default.
* [Random access](#finite-random-access-sources) describes the worker API.
* [Upper band](#independent-upper-band-measurement) explains the fractional
  phase test. Its fitted curve stays outside the signal path.


## Transport

- include/ac4.hpp and src/frame.cpp follow I 4.2.1, 4.2.3.1, 4.2.3.11, 4.3.1, 4.3.3.2, 4.3.3.12, G.3 and G.4. II 6.2.1.1 and 6.3.2.1 extend the header. src/bits.hpp implements I 4.2.2 and 4.3.2 using a 64-bit intermediate checked at each digit. tests/check.hpp and tests/transport.cpp invert those syntax rules. Tests divide the whole polynomial independently. The CRC covers the complete size syntax including the escape in extended sizes, since G.4.2 protects frame_size and G.3.2 defines that element as both fields. Visually checked I p.316.
- I tables 83 and 84 give internal lengths. For duration, rounded fps labels and exact ratios differ. Use the ratios, checked against II E.2 table E.1. II 5.11 table 47 decides phase, including zero after an earlier frame. The difference of consecutive truncated cumulative counts reproduces all five phases. This reports the base-rate count before any PCM exists. Visually checked I p.74 and II pp.110, 222. A source change is reported separately from a rate change, following I 4.3.3.2.2.
- Fill may contain arbitrary bytes (I 4.3.1.1). The index is relative to the aligned end of the TOC. When a lone substream lacks a size the end of its syntax is unknowable here. Expose the remaining extent as an upper bound, mark explicitSizes false, and never strip apparent zero padding. Do not search inside damaged frames for a replacement sync word.

## Presentation routing

- src/toc.cpp, include/ac4.hpp and tests/groups.cpp follow I 4.2.3.2–11, 4.2.14.15, 4.3.3 and II tables 4–5, 6.2.1.1–14, 6.3.2 and oamd_common_data (pp.140–141). Visually checked I pp.70, 77–78 and II pp.115, 119, 160. Table 80 names the element both emdf_reserved and emdf_protection. Its two length codes cover 0, 1, 4 or 16 bytes each. Table 90 uses a long bitrate code when the third bit is set. Channel prefixes diverge at seven bits, so the legacy reader rejects reserved modes there.
- II 6.2.1.3 configurations 1 and 4 declare fewer groups than calls to the group specifier. Read every call, including the DE role, in the order described in 6.3.2.6. Use the largest referenced index plus one (6.3.2.1.8). For no references use zero. For index holes the number of independence bits is ambiguous. Reject those frames and conflicting factors in shared groups. For I 4.3.3.7.8–9 require consecutive audio entries for a multiplier. Check HSF as a separate index.
- For bitstream version 1 configuration 7 the inner presentation is bounded by the signalled byte count, measured from the extension payload even when unaligned. II table 4 selects the nested syntax once. The public presentation records the inner routing and outer compatibility. For later unknown presentation versions the parser walks the common syntax but disables selection. No claim of forward compatibility.
- Group metadata is structural. Object assignments are consumed to locate subsequent fields. Additional OAMD bytes have their own outer length, so skip their contents. No reconstruction or rendering is implied. The direct object count codes 6 and 7 and ISF codes 6 and 7 lack entries in the syntax arrays and are rejected.

## File inspection

The inspector walks I annex G frames and applies the TOC timing above. A synthetic stream exercises I tables 2, 4 and 14.

## Decoder-specific information

- include/movie.hpp, src/dsi.cpp and tests/dsi.cpp follow I E.4, E.4a and E.4b and II E.5–E.12. Visually checked I p.306 and II pp.227, 230, 236. The missing closing brace before else on I p.306 is resolved by the single-substream rules in table E.5a. For an envelope use configuration 31 for a single substream. In version zero the flag is explicit.
- II E.6.1 gives length-delimited presentations. Parse versions 0 and 1 within those bounds and preserve the version of opaque entries including version 2. A version 2 TOC is a separate concept. The optional final byte of a version 1 description can signal an extra nine-bit ID that supersedes the short ID. Use remaining bits in that description, never bytes of the next entry.
- DSI is selection metadata. I E.4 and II E.6.1 require using the actual TOC. Never infer a positional mapping for multiple presentations. match requires compatible version and ID, or a unique anonymous TOC presentation for an anonymous descriptor. A missing or ambiguous match has no index.

## Movie sample tables

- src/movie.cpp and tests/movie_fixture.hpp implement the non-fragmented track subset of I E.1–E.4 and II E.1–E.5. II p.222, table E.1, was checked visually for both allowed index 3 clocks and the two rates that require 240,000 ticks per second. The MP4 sample is the raw frame without the annex G header. Frame rate, sampling rate, bitstream version and sync state must agree. Sample entry channel count and sample rate are ignored per II E.4.
- The ETSI annexes refer to ISO/IEC 14496-12 for ordinary box layouts. That separate document is absent. The base box, full box and sample-table code uses general container knowledge. Only local data references and a single clear AC-4 track and description are supported. The index retains media time. Timeline applies rate-one edit lists and empty edits to translate playback positions, without inferring an encoder delay.
- Tests in tests/movie.cpp use minimal box trees, omitted unrelated headers, two chunks with a one-byte gap, both widths of chunk offset, extended box lengths, explicit and default sizes, two clock scales and inconsistent tables. These are structural fixtures, with synthetic TOCs and uninterpreted payloads.
- Conventional tracks can use a compact `stz2` size table in place of `stsz`. Read four-bit entries high nibble first with zero padding for an odd count, or eight- and sixteen-bit entries in file order. Require exactly the declared extent and feed the expanded sizes into the same chunk and media-range checks. This interpretation uses general container knowledge and generated cases in tests/movie_reader.cpp.
- For a complete MP4 callback source, sample offsets and fragment bases remain absolute even when a box body is read into a separate buffer. In the supported header versions, the largest clock prefix occupies 2 + 10 + 1 + 3 + 2 + 1 + 4 + 1 = 24 bits (I 4.2.3.1, II 6.2.1.1). Read three bytes per sample for indexing and parse the first TOC for selection. A catalogue request checks the first clock only. Later TOCs are read at decode time. Tests place an unreadable 4 GiB interval inside `mdat` or before the fragments and exercise short reads and clocks on both sides of the inspection boundary.

## Payload bounds and efficient frame rates

- include/payload.hpp, src/payload.cpp and tests/payload.cpp use I 4.2.4.2 and 4.3.4.1, II 5.1.3 table 18 and II 6.2.2.1–2. Checked I p.33 and II pp.56–57 visually. I includes a byte alignment before audio, II omits it. Both end on a byte because the initial field pair is 16 bits and each seven-bit extension carries a continuation bit. The reported audio extent includes fill. The remaining metadata extent may include undelimited trailing fill.
- The caller buffers a whole transmission unit. Check the starting residue, consecutive counters, stable local routes and group length, then concatenate each selected index separately, allowing empty fragments. Figure 7 keeps the presentation substream in the first frame. On a missing frame this reader fails the unit. There is no error concealment.
- Object count correction in src/toc.cpp and tests/groups.cpp. II 6.2.1.11 suggests a six-value array with a final seven and uses a loop count without adding LFE. II 6.2.2.2 note 1 refers explicitly to 6.3.2.10.2. Its table 60 reserves codes 5–7 and adds LFE to the full-band count. Use the latter, which also permits code zero to carry LFE alone. Bed starts use tables 62, 64 and 65. Split bed continuations have no new assignment here. Their full state needs the later object stage. Visually checked II pp.162, 164–165.
- For movie fragments in src/movie.cpp and tests/fragments.cpp, I E.5 and II E.2–E.3 require a sync sample at the start of each AC-4 fragment. Resolve duration, size and flags from the run, then the fragment header, then track defaults. Bound signed data offsets before addition or subtraction. Require continuous decode time when timestamps are present. A fragment for another declared track can be skipped. A reference to an undeclared track is corruption.

## Inverse transform and switching

- include/synthesis.hpp and src/synthesis.cpp implement I 5.5 and 6.2.7. Checked rendered pp.186–190 for the signs, indices, window definition and table 186. Use an original, positive-exponent mixed-radix FFT (2, 3, 5). The negative signs on both rotations cancel. Construct immutable plans once on demand and keep each channel’s history independent. See [the kernel comparison](dsp.md). Reject invalid sizes and non-finite or out-of-float-range spectral inputs before changing state.
- Pseudocodes 62–64 divide by N before adding windows. The example on pp.190–191 mentions a factor of two. Doubling just the incoming half violates alias cancellation. The implementation follows the equations, with an analysis transform scaled by two for round trips. See [full scale](#full-scale-and-the-detector) for the independent level checks.
- The KBD denominator includes p=N while the kernel domain is printed as p<N. Extending the symmetric kernel by its endpoint makes the squared overlapping window values sum to one. The local right-half index in step 6 is interpreted relative to N in the definition on p.189, giving the reflected left half. For unequal blocks the shorter taper is centered and the padding uses the previous or current length as appropriate. Clear unused history beyond the delayed half to prevent stale samples after lengthening.
- tests/synthesis.cpp integrates the Bessel kernel by quadrature independently of the implementation's power series. It checks the direct cosine basis for every size and rate in table 186, then performs direct analysis of impulses and tones across unequal blocks. The tests exercise synthesis in isolation and do not establish codec output quality.

## Long-block ASF

- include/asf.hpp, src/asf.cpp and spectral-tests/asf.cpp use I 4.2.5–4.2.8, 4.3.5–6, 5.1.2–5, 5.2.8.3, A.1, B.1, B.4 and C.11. Scope is SIMPLE mono or stereo, 2,048 lines per frame. Inverse quantization uses signed magnitude to the 4/3 power. Table 41 and pseudocode 21 place the first active band at the reference scale, with deltas on following active bands only. Magnitude escapes follow all tuple signs per table 40. Reject codes 12–15 and out-of-range magnitudes or factors. Visually checked I pp.142, 145, 172, 284.
- I 5.1.4.2's first sentence says false twice with opposite consequences. Table 42 and the next sentence agree on true for presence. Use the first nonzero mean-square level, then differential levels, leaving an escape band empty. Pseudocode 57 assigns postincrements back to their own variable. Interpret as incrementing once, since advancing by 255 draws with those increments gives the next sequence-counter seed from pseudocode 24. Reset per ASF input. Stereo correlation across noise-filled channels remains unverified.
- tools/books.py reads only numeric arrays from the locally supplied, digest-checked Part 1 attachment. It never compiles or executes the file. The binary pack and source tables stay outside version control. The public PDF p.2 and the attachment provide no verified GPL-compatible grant to redistribute the supplied C file. No third-party code has been incorporated. Redistribution rights to the numeric pack remain unverified. The tests write the bit syntax from the standard, selecting codes by symbol index from that same local data. This checks interpretation and synthesis, not independent accuracy of the tables themselves.

## PCM experiment

- include/music.hpp, src/music.cpp and the PCM output path join I tables 16, 19–23, 34, 36–42 and 66–69 with I 5.5. This isolated experiment uses a single version 0 SIMPLE presentation at rate index 13 with minimal inactive tool flags. No coded sample-rate conversion is needed at this index. The output is the raw floating-point output of 5.5, before 5.6 alignment, further metadata processing, final level calibration or trimming. This is an intermediate signal. See the C playback boundary for exported units.
- A tone test evaluates a one-bin spectrum directly with a quadrature KBD and overlap. The three generated frames have a +1 quantized first coefficient and reference 140, yielding +1024. The second channel has the opposite sign. Each comparison includes startup overlap. The MP4 fixture carries those same raw frames. The synthetic tests do not measure external PCM agreement.
- The shared stereo path uses I 4.2.6.4, 4.2.10, 4.3.8, 5.3.2, 5.3.3.2 and 5.3.4.1. Pseudocode 59 on p.174 contains a repeated conditional and two successive else branches. Table 114 resolves these as mutually exclusive modes 0 (identity), 1 (selective mid/side), 2 (all mid/side), 3 (prediction). For mode 3 a disabled pair is identity with zero predictor. A group begins with zero predictor unless time prediction is signalled. Verified the matrix on p.175 visually. The tests use explicitly chosen deltas for each mode.
- Grouping and switching extend that implementation using I tables 37–39, 100, 106 and 109, pseudocodes 3–6, 25 and 59 and tables B.1, B.4–B.7. Checked the rendered band tables on pp.283–287. Count each half as 1,024 divided by its transform length. Consume a grouping bit between equal lengths only. At an unequal half boundary force a new group without reading a bit. An implicit full block uses five-bit section increments. For partial blocks use the signalled length index. Compact grouped offsets include only transmitted bands. Apply stereo in grouped order, then scatter into zeroed windows. This permutation commutes with a matrix shared across the windows of each band.

## Switching checks

- A switching test packs all 16 combinations from I tables 100 and 109 in 44.1 kHz mono. The comparison sums one spectral component per short block into the absolute output timeline using both adjacent tapers.

## Generating numeric data

tools/books.py verifies both original ZIPs, their single members and the Part I PDF against SHA-256 pins calculated from the supplied copies. It reads numeric initializers as data and checks shapes. The address pattern is the TS publication directory and matching p0.zip filename for each edition. Network retrieval is unverified. The local build needs Part I pp.284–287 for the band edges missing from the C attachment. Checked the rendered rows of B.4–B.7, including the 384, 480 and 512 endpoints. B.2 prints 920 where tables 101, 104, 107 and B.6 agree on 960. Use the actual edge matching twice the base length. The local pack checks ascending offsets in multiples of four. No redistribution of the generated data is assumed.

## Base frame and window geometry

src/asf.cpp, src/music.cpp and spectral-tests/rates.py use I tables 37–39, 83–84, 100–110, pseudocodes 3–6 and annex B. Visually checked pp.85–90. The depth of the frame is four subdivisions for split frames, three at 768–1,024 and two at 384–512. For an unsplit frame below 1,536 read the single two-bit transform code directly. At 384 and 512 code 3 is reserved. Section lengths still use the signalled code, including three-bit lengths at full 384 and 512. Select the offset column by the transform family and code, with the last offset equal to the actual block size. No band edges remain in source. The numeric input is bounded and validated before indexing.

The independent writer derives internal lengths from cadence and reconstruction ratios, and computes the cosine sum in a common timeline with numerical quadrature of the window kernel. The PCM command emits the internal sample count. Its nominal frequency describes the target clock after a later rate conversion. This measurement precedes that conversion.

## High sampling frequency and noise

I 4.2.3.2 configuration 5 routes the main and HSF streams by index. src/asf.cpp and src/music.cpp use I tables 17, 36a, 39–42c, 100–108, B.1–7, pseudocodes 18 and 21–25 and clause 5.4. Checked pp.34, 45, 48–49, 138 and 145 visually. Validate the target frequency separately from base block length. Preserve the two forbidden full-window choices in table 105 for 384 and 512 at four times rate.

Table 39 stops reading section headers at the nominal maximum. Pseudocode 18 adds a six-bit count, but table 36a has no new section headers. The supported case therefore has a final section that covers all remaining bands and may straddle the 48 kHz edge. Split that section by frequency while retaining its codebook. Reject gaps and any overrun beyond the extended count. Read the base layer first, then HSF with the same scalar and noise presence state. Process noise in group order after collecting both layers. Table 17 transmits one set of extension counts for all channels. Reject disagreements on whether a second count is needed. For joint stereo the selective masks cover the nominal count only. Global mid/side is applied throughout. Interoperability of these readings remains unverified.

spectral-tests/hsf.py places analytic lines at both ends of the transform, checks unequal section widths and tests differential gain across the split. The noise oracle uses closed triangular sums for both indices across complete and partial cycles, rounding the two table operands and their sum to binary32. The escape neither changes the level nor consumes a draw. spectral-tests/asf.cpp checks every line for five seeds at all three multipliers and a separate mixed 128/256 base-window case, including an HSF-only first scale.

## Arithmetic intervals

src/range.hpp and spectral-tests/range.* use I 5.2.8.2, pseudocodes 40–49. Checked rendered pp.164–168. Use direct integer division instead of the bit-at-a-time quotient. The uppermost symbol receives the remainder. The 33 cumulative boundaries describe 32 intervals with indices 0 through 31. A literal inclusive 32 in pseudocodes 48 and 49 would read one past the table, and the maximum target is already inside interval 31.

Keep one bounded lookahead cursor and advance the main cursor only on termination. Beyond the input end speculative bits are zero. Require the full consumed prefix, including termination, to be present. The test writer finds the shortest complete binary prefix by enclosing it in an arbitrary-precision integer interval. It intersperses markers between seven differently sized messages to check the exact final bit. A shortened message may itself form a complete prefix. Check the enclosing fixture length before parsing. Also tested bit flips and random input.

tools/books.py extracts table C.1 from the pinned PDF and serializes C.2–16 and C.6 predictor matrices from the authenticated numeric attachment. Checked pp.297–298 including the flattened matrix stride.

## Speech spectra

include/speech.hpp, src/speech.cpp and the SIMPLE route in src/asf.cpp use I tables 20–23, 34, 36, 43–46 and 111–113, pseudocode 7, clauses 5.2.1–8 and annex C. Visually checked pp.49–50, 149, 154–155, 157, 160–162, 164–168, 170 and 297–298. Each track keeps independent history. An SSF I granule resets both random streams, predictor history and the prior envelope. Table 46 has the extra startup envelope only for short I granules, despite the blanket I-frame sentence on p.163. Dither advances for every coded bin, noise only for zero allocation. The tests use an independent interval encoder, direct matrix sums, closed random indices and midpoint quadrature for the conditional Laplace mean.

- Pseudocode 28's loop would begin with the sort cursor already at the end. Reinitialize it to zero as required to accumulate the highest levels first. For equal levels use all bins to distribute the remainder. Convert the real frequency reuse value to Q10 by nearest integer. The text gives a precision without a tie convention. The equal-envelope test computes the resulting threshold without sorting. General nonuniform allocation interoperability is unverified.
- Page 160 gives the exact sign as a function of time index and output bin. Prefer that to the uninitialized running sign in pseudocode 36. Round the phase by floor(x+0.5) as in the displayed equation. Apply the negative-phase reflection from pseudocode 39 separately. Table C.6 describes the flattened index, with phase innermost. Store past output spectra with zero unused bins and the current envelope at delay zero. A prediction needing a missing nonzero history envelope fails closed.
- There is a coverage gap in I 5.2.8.2. Pseudocode 50 gives a minimum coefficient index of zero. Pseudocodes 51–53 evaluate a signed interval about that index. The first left boundary need not have cumulative probability zero, and at the clamp of ±10 the supplied CDF does not span the unit interval. A symmetric negative index search or assigning tails to the end bins would change the specified code. Use only intervals defined by 50–53 and return unsupported when none contains the target. A generated allocation-20 target of zero exercises this rejection. This ambiguity remains open.
- The first test oracle missed the square root on the variance-preserved post gain above band 1. Pseudocode 32 confirms that branch. Corrected the calculation and increased numerical integration resolution. No reference output was used. The prediction matrix series adds coverage after the first I/P test and tests explicit lags followed by zero deltas. The standalone tests compare all reconstructed lines including the zero tail.

## Rate multiples

I 4.3.3.2.7, 4.3.3.5.3, 4.3.3.7.8–9, tables 83 and 87 require consecutive decoding in the multiplied presentation. Divide the internal frame duration equally, read independence flags in stream order, and keep the same overlap history. The first flag governs global independence for this one-presentation path. A single HSF index does not establish the location of multiple HSF payloads. Combined HSF and multiplied presentations remain unsupported. A synthetic test encodes successively doubled line amplitudes and checks order and continuous overlap analytically.

## Channel elements and simple coupling

src/asf.cpp implements I tables 19–35 and 93–98 for SIMPLE elements and II 6.2.3.1 and 6.2.4.1–3 for S-CPL and SIMPLE 22.2. Use the effective frame length for LFE with the band field width in tables 106–108. LFE is decoded first, kept out of the joint matrices and placed last for modes 4 through 14. For 22.2 both LFE tracks precede the eleven pairs in II table 21. The two speaker positions represented by additional channels depend on the mode. The 3.0 element is available independently. I 4.3.3.7.1 restricts its presentation context to dialogue or enhancement.

I 5.3.3–4 and II 5.2–3 specify matrix order and placement. Checked rendered I pp.176, 178–179 and 181–182 and II pp.61 and 63–64. Factor three-track matrices into two directed stereo operations. Reverse both directions for selectors 6–11. Four tracks use two pairs followed by cross-pairs. Five tracks combine a triple with a pair followed by cross-pairs. Test scalar products use independently expanded rows for a particular pair of gains. The group order for the center differs between I table 33 and II 6.2.4.1. Read at the point specified in each syntax. II table 19's example exchanges D and E. Use the table ordering, which agrees with I table 182. Additional SAP uses its corresponding source layout. Only apply joint transforms to matching tiles. In II table 20 use the signed prediction gain when full SAP is enabled and zero otherwise, since the target already carries the residual with unit weight. This reading is unverified on a conformance stream.

src/music.cpp applies II table 23 in the time domain after synthesis. In wide mode return screen positions before the wide positions. Output order is documented in the integration guide. spectral-tests/channels.py and channels.cpp check the mono component, separate center, both pair assignments, directed matrices, additional SAP, two LFEs and independent cosine sums. The malformed-input checks flip single bits and truncate every byte of a representative element of each mode, with separate random cases.

The two forbidden block choices in I table 105 concern signalled non-long transforms. LFE carries no transform code. Use the implicit full window of table 35 and the explicit 1,536/2,048 LFE widths of table 108 at 192 kHz. The additional short-frame LFE test failed under the earlier guard. Its first fixture also omitted the mandatory reference scale factor on empty spectra. I table 41 requires it.

A diagnostic for the input with digest prefix 234a21fc965d found a presentation version of 2. II 6.3.2.3.1 requires decoding it but II 6.3.2.7.2 gives a channel mapping only for version 1 and refers back to I for version 0. Applying table 56 directly suggests mode 6. Following I tables 33, 35 and 39 on that assumption, the first audio payload has 12 bytes, a six-band LFE limit and a nine-band first section. Reject this interpretation. No stream-specific fallback or inferred remapping is used. This does not establish file damage.

## Extended channel cores

MusicAsf::core stops exactly at the first A-SPX payload for an extended codec mode. I tables 20–38, 49–50 and 59–60 and II 6.2.4.1–3 and tables 73–74 determine core track counts, configuration and companding fields. The one-bit dynamic immersive prefix takes precedence over the other three-bit prefixes. An I-frame establishes configuration for later frames on the same path. No additional companding flag is read for uncoupled A-SPX 7.X in I table 33. The two disabled channels in I table 184 and corresponding zero rows in I 5.3.4.1 and 5.3.4.3 are placeholders until coupling. II 6.2.4.1 places additional immersive residuals after A-SPX. The core exposes the bit position and leaves those tracks unpopulated. ElementDecoder rejects any such incomplete PCM request.

I tables 38 and 106 disagree about the side width for dual band limits. Follow the bit-count column of table 38 for a shared window and table 106 for a separately coded side. Use I 4.3.5.13 to map the master count by the largest transform of the associated pair, extracting B.8–19 from the pinned PDF at build time. Checked rendered pp.288, 290 and 296. Project each grouped residual into the primary tile before pair processing. Reject a larger residual until the joint mask extent is established. The tests check a mixed pair where five low bands at full length cover three at half length, separate and synchronized companding flags, and the exact end bit of 166 generated elements. A-CPL synthesis requires subsequent filterbank processing.

## Analysis, alignment and synthesis

src/qmf.cpp and include/qmf.hpp implement I 5.6 and 5.7.1–4, checked against the rendering of pp.192, 194 and 196–197. Express table 188 as d_ctrl times the frame size less half a frame, then subtract 672 for long frames or 480 otherwise. Test all rows separately against the delay table extracted at build time. No high-rate interpretation of table 189 is assumed. The six slots of inter-frame delay are explicit at synthesis.

Use the positive exponent of pseudocode 65, factor its half-bin and half-sample phases out of a positive 128-point transform. Pseudocode 66 explicitly uses 2n − 255. The displayed formula on p.196 appears to say 2n − 4N − 1. For N = 64 the former gives a combined phase proportional to the sum of analysis and synthesis positions less 128. Thus at positions summing to 128 the subband contributions align, and the reversed input and nine whole slots give a 577-sample peak lag. The extra negative unit would change the sub-sample alignment relative to the common prototype. Used the explicit algorithm, checked against direct complex sums, impulses and tones. This choice remains subject to conformance testing. No external audio samples informed it.

The filterbank path adds alignment, analysis and delayed synthesis to SIMPLE at the internal sample rate. The test compares each channel independently with a delayed analytic IMDCT. The resulting approximation error includes the filterbank ripple. The lag is relative to the IMDCT output, with no statement about encoder lookahead or presentation trim.

## Companding

I 5.7.5.2, rendered pp.198–199, distinguishes averaging the levels before exponentiation for independent tracks from averaging the gains after exponentiation for synchronized tracks. src/compand.cpp accepts one aligned interval and independent per-channel crossover bounds. The tests use exact powers of two and a silent slot to distinguish both operations, check eight control combinations and verify untouched guard bands. The kernel has no effect on a SIMPLE stream. It still requires an A-SPX caller for coded content.

## A-SPX data and pairing

src/aspx.cpp follows I 4.2.12, 4.3.10 and 5.7.6.3.1–5, I table 213 and II table 8. Checked the rendered master frequency templates on p.203, the fixed borders and resolution calculation on p.211 and the stereo equations on p.216. tools/books.py reads the templates from the digest-checked original. The differential offset of each A-SPX tree is the middle symbol in A.16–33. src/prefix.hpp bounds the tree depth and rejects duplicate and overlapping codes. For time differences, storing the previous quantized value at each QMF band lets a new group read the previous group containing its first band. This gives both mappings of pseudocode 80. Retain noise history separately per pseudocode 81.

Table 53 cross-references a rounding note for the right relative count in VARVAR. Use I 4.3.10.4.7 for both variable classes. For the single fixed envelope use 1.5 dB. For the high-resolution assignment in FIXFIX use the first interval as in pseudocode 76. A negative dequantized energy in the special case at the end of pseudocode 82 cannot occur with the preceding exponential. No change is made in this case. The finite guard of ±256 on accumulated indices is an implementation limit. On loss of envelope history reject time deltas until independent data.

spectral-tests/aspx.py writes packets with a known constant signal level across frequency, a one-step change in time and equal pan levels. The paired test uses all 18 trees across the set. Additional unaligned packets exercise the fixed four-envelope grid, mode override and cross-frame history.

## A-SPX high-frequency construction

src/extend.cpp implements I 5.7.6.3.1.4–5 and 5.7.6.4–5. Checked the rendered pp.219–220, 224 and 231. Form even-distance patches with a bounded retry if the initial patch goal does not advance the target. Limit subband groups while preserving patch edges. Keep the upper signal border if eliminating a narrow final patch leaves unpatched bands. Use a centered discrete polynomial basis for the cubic fit. This gives the same least-squares slope without a general matrix inverse. The reciprocal in 89 is a control. Apply the gain derived in 85 directly, as shown under [high band decisions](#high-band-decisions-and-remaining-ambiguities). Read table 195 from the pinned PDF, using the printed previous-mode rows and current-mode columns.

Two literal readings are superseded here. See [complex prediction](#complex-prediction) for the second term of alpha0 in 87 and [mean power](#a-spx-envelope-power-revised-reading) for the QMF denominator in 90. The limiter flag governs pseudocodes 96–101. The adjustment energy in pseudocode 99 excludes noise at the specified sine and pointer positions. The literal assembly in 107 and 108 adds both components. The implemented gate follows the energy budget in 99. Use the last index as the starting state for noise and tone advances and count actual QMF samples since the left border. This converts both operands to the same time unit. Keep generated overhang for a variable start. Time-interleaving replaces regenerated bands. A tone suppresses frequency addition within its high-resolution group. The later checks below cover partially occupied groups in 5.7.6.5.2 and time masks crossing a variable right edge.

spectral-tests/extend.cpp constructs one known patch from subbands 10–19 to 22–31. It checks its gain, the complex noise sequence and tone phase across two frames, waveform addition and replacement, a silent limiter input and malformed grids. The direct sum uses the locally generated noise data and an independent expression for the sample index. These examples do not measure conformance of the polynomial fit or prediction for real material.

## Single-presentation filterbank path

src/music.cpp, src/extension_chain.cpp and the measurement path follow I 5.7.1–2, 6.2.8–10 and II 6.2.2.2. Accept grouped bitstreams with a single version 1 presentation, one channel-coded element and a distinct metadata stream. Treat metadata as an opaque extent in this path. This is dry diagnostic PCM. Reuse the same channel histories at ordinary independent frames and reject discontinuities. Controls are held for the number of frames in I table 188. Compand before patch processing, respecting I table 212 order and the actual range of the signal envelopes. The six slots of total delay include the three or six used by high-band generation. LFE is delayed without extension. The initial control queue passes aligned samples through unmodified. The queue and filter tail are not flushed at EOF.

The generated stream uses all-slot waveform replacement to identify unexpected early or repeated output. The measurement command accumulates float peak and RMS without storing a complete PCM file. It is checked against the separate PCM writer. Only the number of generated frames and their sample statistics are observed for additional real inputs. No listening or external reference comparison is involved.

## Advanced coupling

src/coupling.cpp implements I tables 59–65, 143–144 and 197–208 and pseudocodes 109–121. Checked rendered pp.233, 235 and 245–246. tools/books.py extracts the parameter-band maps, all-pass regions and coefficients and alpha and beta quantizers from the pinned PDF. Use center offsets for signed gamma and differential symbols and zero offsets for all other first symbols, per annex A. Derive the first transmitted parameter from the mapped crossover subband per table 65, even though pseudocode 121 starts at zero. Only process bands at or above that crossover. The optional second set can use the first for temporal prediction.

Use one all-pass state per active decorrelator. Reverse each denominator for its numerator and retain both input and output before the transient attenuation. Pseudocode 112 calls the previous state the previous frame. Pseudocode 113 takes QMF subsamples without a time sum. Update the envelope once per subsample using all 15 maximum-resolution bands for the ducker. This time base is unverified. Interpolate the products themselves in pseudocode 119. Multiplying the interpolated terms would give a quadratic ramp. Use the zero startup set specified below pseudocode 110.

spectral-tests/coupling.py tests 96 combinations of the four frequency partitions, quantizers, interpolation, parameter-set counts and coding modes. The numerical checks include a 15-slot linear transition, steep changes, the analytic first impulse of the delayed decorrelator and the three-way transform. The damage tests exercise the parameter payload and its generated numeric pack separately.

## Coupled channel integration

I tables 202, 212 and 213 and II 4.8.3.11 and 5.2–5.5 set the channel order. Checked II pp.64 and 66 visually. For immersive mode 1 or 2, the A-SPX data interrupts the spectral element before the additional residuals. The spectral reader calls the extension reader at that point and then resumes with the original group layout. Mode 1 uses the unit center and matrix gains of table 23. Only mode 0 uses the larger gains. The post-processing attenuation of II 5.4 is required for the reduced core mode under 4.8.3.11.2. This implementation uses the full output set. For wide A-CPL, II pseudocode 2 refers to the front decorrelator inputs before assigning them. Use twice the current inputs as subsequently assigned. Keep screen before wide in the return array.

For I 7.X coupling, add_ch_base selects the additional channel sources. The surround pair receives its gain whether or not it passes through the coupling kernel, using I table 202 and pseudocode 120. For 3/4/0.x with no signalled add_ch_base, apply the surround gain once and leave the front pair unchanged. Additional zero input tracks are synthesized as silence and reconstructed only after A-SPX. The generated CLI test checks full stereo with a nonzero independent calculation. The twelve other full A-CPL and eight additional immersive layouts are silent for routing and syntax coverage.

### Joint channel coupling
Part II 5.6.3, pseudocodes 3–11 and 6.2.6 define the A-JCC fields and rendering. Read figures and matrices against the PDF on pages 73, 75 and 76. Part I tables 197 and 203–206 supply the shared bands and decorrelation rules. Interpolate the two endpoint transforms applied to the same current signals by linearity. Ramp the old and new core mappings independently on a core-mode change. Only the full output mapping is exposed. The prefix trees use the additional official attachment arrays in the local build pack.

### External clock
Part I 4.3.3.2.6 tables 83–84 (PDF page 74), 6.2.15, Part II 5.11 table 47 (PDF page 110). Converter coefficients are a local design since only the ratios and output schedule are prescribed. Use a 256-tap Blackman-Harris window on a sinc at 96 percent of the smaller Nyquist frequency, normalize each phase at DC and delay by 128 internal samples. Identity conversion bypasses filtering. For P/Q, subtract the preceding fractional output count from each target time before converting to the input grid. Keep history across frame boundaries. The impulse test includes the PCM delay and the entire analysis/synthesis chain starting at the output of the inverse transform. No encoder priming assumption is folded into that measurement.

### Level and routing metadata
src/metadata.cpp follows I 4.2.14.1–4 and 4.3.12, II 6.2.2.3, 6.2.7, 6.2.9 and 6.3.8–10. Treat each tool size as a bit count and retain its bit offset in its parent. The DE classifier uses II pseudocodes 30–36 even when an immersive output contains additional speakers. The modern presentation parser is for a channel presentation with no alternate targets and no custom immersive downmix. Preserve prior mix gains when absent. Read RTLL compensation in the legacy extension per II 6.2.7.3. A programme boundary unary code is limited to nine shifts (I 4.3.12.3.21).

Checked I pp.108–111, 115, 117, 258, 271 visually. Use 2 raised to gain divided by six for dB2 and ordinary amplitude ratios for plain dB, including LFE. I 6.2.17 tables 217–219 use speaker identifiers. Translate to decoder order before summation. Method 0 with no preferred method falls back to LoRo. Include the stated +1.8 and −3.2 dB crossfeed factors in method 3. Coefficient levels in tables 149 and 149a are rounded quarter-octaves. Compute the exact binary factors. No peak normalization or limiter is inferred.

### Dynamics
For single-stream controls the player holds the first available programme gain over the filter priming interval. This is a host policy for the missing earlier value. It avoids an initial level step when the first control packet becomes due. DRC and dialogue processing still wait for their scheduled packet. The generated mono case in tests/offline/player.cpp checks the complete waveform, including the first nonzero sample, against the unprocessed signal with a −6 dB2 adjustment and centre fold.

src/dynamics.cpp follows I 4.2.14.5–10, 4.3.13, 5.7.9 and II table 69, with I annex A.62 prefix offset. Verified I pp.124, 127–130 and 257. tools/books.py generates the default profiles from the pinned I PDF. Apply table 75's references along subframe, band and group axes in that order. Table 169's subframe duration determines update boundaries. Direct dB2 gains use binary conversion. For curves, use the explicit base-ten conversion on I p.256. The implementation accepts a supplied level in dB relative to dialnorm, measured before enhancement. Compare current and stored levels in dB to implement the attack and release power ratios. Use the old smoothed value to avoid a circular definition. Use reset on the first slot only. Treat a missing gain packet as no direct gain. Keep a configured curve until it is replaced or an independent frame resets it. Repeated configurations share parameters and have separate gain fields per table 74. No DRC grouping for isolated 3.0 is given in table 168.

### Dialogue enhancement
src/dialogue.cpp uses I 4.2.14.11–13, 4.3.14, 5.7.8, A.58–61 and II 6.2.7.5–6. Confirmed rendered I pp.132–133 and 249–254. Read the nonlinear pan vector and band endpoints from the pinned PDF, compute the piecewise uniform parameter grids and preserve the sign of cross-channel weights. The eight bands end at QMF band 40. Higher bands pass through. Interpolate the change from identity at slot centers. For hybrid processing accept isolated signals explicitly in L, R, C order, or the single cross-channel or mid signal first. Reject a required missing signal.

The loops use a compact ch index, but I 4.3.14.5.3 resets parameters of any channel absent on the previous frame to zero. Retaining the previous compact row on a mask change can substitute left for right. It caused impossible table indices on 15 additional files. Keep previous parameters by speaker and clear unused speakers. The independent two-channel to right-only case failed before this change, then the generated case and all 27 first-presentation scans passed. The secondary core parameters have separate temporal history.

### Music controls and output units
src/playback.cpp and src/music.cpp use I 5.6, 5.7.8–9 and 6.2.12–17. Retain the controls alongside the delayed QMF data. For a curve side chain use one broadband RMS level per time slot from the unenhanced QMF complex power averaged across channels. The modulation is unnormalized and the prototype sum of squares is approximately 64, giving a power divisor of 64 squared. Smooth in the gain processor. Apply optional dialnorm and RTLL during the gain step. Mix after rate conversion. RTLL uses II 6.3.8.2.2. With all controls disabled there is no compressor, automatic normalization or enhancement. The active-control path requires exactly bounded tool fields.

I 5.1.3.2 supplies spectral scaling and I 5.5 the inverse transform normalization. I 4.3.12.2.1 and 5.7.9.3.3 specify reference levels and a relative gain. Neither these clauses nor I 6.2.14–15 identifies the integer amplitude corresponding to full scale in exported float32. I 4.3.13.3.8 specifies as many as 256 DRC bands at 192 kHz while I 5.7.3 fixes the analysis bank at 64 with up to 32 slots. Expose high-rate SIMPLE PCM before that bank and require explicit calibration for nonflat curves. Do not choose a divisor from observed peaks, reported dialnorm, or a different implementation. No absolute calibration was verified.

### Object signal assignments
src/toc.cpp and src/object_layout.cpp interpret II 6.2.1.9–11 and 6.3.2.8–10. Checked tables 60–65 visually on pages 162–165. Keep the speaker order, ISF ordinal and core and full assignments separately. The direct object count is the number of full-band signals plus an optional LFE as in table 60. Decode LFE first per 6.2.3.2, then map to its labelled bed position. For split beds or split ISF, carry unused labels into the next continuation in this group. Keep TOC inspection possible when too few signals have arrived to cover a bed. A complete layout requires every label and has a local cap of 128 tracks. A-JOC allows surplus full-band signals after the static assignments. Treat those as dynamic objects and place the additional low-frequency signal at index zero per 6.2.3.4.

### Direct object essence
II 4.8.3.10.4, 6.2.2.2 and 6.2.3.2–3. Interpret the switch in objs_to_channel_mode as selecting on the full-band count. Table 60 and the separate leading mono_data(1) otherwise count the low signal twice. Read that mono_data before any full-band codec selector, including for the LFE-only case. Preserve the full-band processing order through QMF and permute for object layout after synthesis. One decoder per audio element, a local limit of 32 elements and no changes of topology. The generated test compares each signal in nine legal count combinations to independent inverse cosine sums delayed by 1,313 samples.

### Timed object properties
II 4.8.3.4, 5.9, 6.2.2.4, 6.2.8 and 6.3.9. Verified pp.185–186, 190, 192, 195–197 and 204 visually. Added a digest pin for the supplied Part II PDF for the timing, distance and divergence tables. Keep a standard precision integer position for the next difference. The extension changes the rendered coordinate by fifths of a step. The first update for an independent object has no deltas. Iterate objects first as in the syntax, expose full state by time block, and copy a preceding object's gain from the same time block. The inactive defaults differ from the active basic defaults. Decode sign as positive for a set absolute Z sign. Use signed three-bit position differences. The common extension bytes are bounded and retained for bed processing. Alternate targets are not selected by this entry point.

### A-JOC matrices
II 5.7.3, 5.8.2.3, 6.2.3.5, 6.2.5 and 6.3.6. Checked pp.80–83, 87, 89, 91 and 96. Extract II table 28 from the pinned PDF. The A.1–12 frequency differences have offset zero and wrap modulo the number of quantization levels. Time differences are centered and do not wrap. The uniform dequantization steps of tables 29–32 are 205/1024 and 205/2048. For a sparse wet row the variable ch in pseudocode 16 is read as de, the index of the current loop. The DE coefficient 1111 has four bits, unlike the other nonzero codes in table 82. Without a valid previous configuration, read new coefficients per 6.3.6.6.2.

Apply each output's QMF grouping before summing the decorrelation input matrix so different rows can use different grids. Interpolate that matrix separately per pseudocode 18. Apply the dialogue gain to the two output matrices only. Pseudocode 17 changes its step after returning the current value and tests a non-strict bound. That would shift a ramp a slot and risk an extra increment. Use the explicit first included slot in 6.3.6.4.2 and take exactly the count from 6.3.6.4.3, preserving the remainder across frames. Use at most two data points as described in 5.7.3.4. Hold the last endpoint when no new data is present.

### Coded objects

II 5.7.2, 6.2.3.4 and 6.3.4.2 drive the A-JOC element in coded_objects.cpp.
Static downmix uses the normal five channels and optional bass. For variable
counts the pair and optional triple syntax determines which transform windows
share side data. A silent signal flag does not delete its coded spectrum.
The permutation in pseudocode 14a applies to variable downmix signals, after
the corresponding extension data. LFE bypasses the matrix. Pseudocode 15
inserts it after the available L, R and C. Metadata is decoded in assignment
order and moved with that track. State and control delays are per group.
Only one coded element per group at the undivided frame rate is exercised.

### Custom channel reduction

II 5.10.2.4–5, 6.2.9.2–10, 6.3.10 and table 59, checked against pages
105–107 and 206–208. Treat the input mask as the presentation mask for a
single element. Select one pair of height carriers when only two are active.
Interpret the reversed Tbr/Tbl in table 59 for code 2 as denoting the pair.
The left signal stays on the left. Keep gain calculations in quarter octaves
as in the stereo coefficients. For the conflicting screen flag description
in 6.3.10.3.3, use the transmitted f1 for the left/right entries and f2 for
the centre entries exactly where tables 39–43 name each coefficient. Mute
the unselected route. Defaults without a flag follow table 130. Apply the
7.X.4 height reuse exception. The dry path retains the coded carriers.
Explicit stereo selection reduces immersive channels through 5.X.0.

### Shared object rendering information

II 6.2.8.1, 6.2.8.8–9a and 6.3.9.9–10a. Parse additional data as a
bounded child cursor. Parse all nine trim entries independently and return
both signed balances. The PDF on page 202 clarifies that the numerator
includes one. Read reserved bits without interpreting them. Reject reserved
modes and invalid surround or height trims. Reuse common gain decoding for
the shared bed and channel tools. Keep the headphone mode as metadata.

### Alternative speaker geometry and timing (superseded for 5.1 and 7.1.4)

II 5.9.2 defines the PCM offset of each update. Preserve the source times
in the object return. One alternative passes the measured lag of the bank and
alignment stages to the renderer, then convert to the external clock.
This assumes the inverse-transform output is the frame origin. It does
not infer a recording offset or an encoder delay. Decode first and
calculate speaker gains outside the decoder.

For ISF use II 5.10.3.4 and annex A.2.1, checked visually on page 213.
The C attachment uses input rows and output columns, transposed relative
to the matrix product. Its five, seven and nine channel names omit the
trailing zero from the PDF. Generate all 60 projections. Apply the column
order in A.3 and insert the bypassed LFE separately. The largest ISF
matrix is for 9.X.4. Leave the extra two heights silent on a six-height
output for ISF. Use the two extra horizontal feeds as wide outputs there.

II 4.8.3.19 and annex F refer to a separate renderer.
The following speaker choices are local
DSP tests. No normative general renderer is claimed. The room panner
uses inverse squared distance, normalizes energy separately in the two
planes and assigns a fraction of power to height equal to positive
elevation. Speaker zones use II table 104 and A.29, inspected on p.215.
Snap chooses the closest permitted point. Transfer width and divergence
to a common spread parameter. Use the shared ramp mixer with
simultaneous updates. Use disabled
automatic trim, explicit optional trim selection and the transmitted
Y warp. Treat every active object at its coded gain without discarding
low priority signals. No individualized headphone processing, distance
model or measured-room correction. For 5.1 reduce beds per 6.3.9.9.
Keep the top middle pair on top front for 7.1.4 unless bed distribution
permits splitting it equally. Route wide to front when absent.

### Comparison method

The comparison measures every original
same-index float for equality, peak absolute difference and RMS error.
Zero-pad to prevent circular wrap and sum the channel cross-correlations
before maximizing the absolute value over the given lag range. A positive
lag means the trial is later. At this global lag report the least-squares
amplitude multiplier on the trial and residual RMS over the common part.
Report channel rows at the same lag. No inferred permutation, gain,
delay or residual is fed into any signal path. Undefined ratios are NaN.

### A zero-offset class transition

The supplied elementary stream reaches a FIXVAR to FIXFIX transition
on the second member of an A-SPX pair at sequences 1 and 13. The previous
right offset is zero on both occasions. I 5.7.6.3.3.1 disallows this
class sequence in prose. Its pseudocode 76 puts the old end at slot 16
and the new start at zero in the next 16-slot interval. These intervals
meet exactly. Accept this noncanonical class transition only for zero
overhang as a compatibility measure. Reject a full slot of overlap.
A synthetic two-interval payload exercises both cases. This decision
used bit positions and the framing equations before PCM comparison.

### Reference interpretation of the alternative timing control

A timing control used the local speaker routes without
reordering. II 6.3.2.10.8.2 defines bed signalling. It does not prescribe
the byte order of an external float file. II 4.8.3.19 explicitly leaves
general object rendering out. The first update assigns the eight dynamic
signals to corners, side and centre with no trim, plus the bypassed LFE.
The second moves the centre signal to the right rear height. II 5.9.2
locates the update at source sample 13,312. The control adds 1,313
from measured alignment and bank delay. The alternative of delaying by
one entire frame would follow I 5.6.2 table 188 for QMF controls. I 5.7.2
scopes that rule to QMF tools. The output renderer operates on PCM.
There is insufficient evidence to choose a different convention solely
from an external onset. The reported gain on LFE is an observation only.
I 5.5 and 5.7.9 give transform samples and relative processing. Neither
defines a common scale for these external files. The remaining small
fixed-speaker signal differences are unresolved. There are no separate
reference spectra, QMF bands or object feeds for fault isolation.

### Presentation choice and pre-rendered audio

II 4.5, 6.3.2.2–3, 6.3.3.1.17a and E.10.2. Offer explicit selection
by zero-based TOC position or by unique enabled presentation ID. Retain
the previous selected ID and reject an unnoticed switch. Permit ID-based
selection to move when the TOC order changes. A stream with several
presentations and no selection is ambiguous. Do not infer language or a
device preference. Use only the chosen presentation and its referenced
substreams. Retain both DSI hints and the actual TOC pre-virtualization
flag. Decode the selected compatible stereo payload unchanged. An
informative indicator grants no permission to reinterpret channel syntax.

Six MP4s carry a version 2 TOC presentation. Each additionally contains
a stereo version 1 DSI description. II 6.3.2.3.1 requires version 2
support, but II 6.3.2.7.2 scopes table 56 to version 1. Reading the
seven bits under that table provisionally implies 7.1. The resulting
element interpretation failed and is incompatible with the stereo
description. The strict path reports VAC4_STEREO_DESCRIPTION.

II E.10.2 table E.11 gives a second, explicit source of the channel
mode and links the presentation by ID. With --dsi-stereo, require
exactly two DSI descriptions, one opaque version 2 entry and one
enabled version 1 single-group stereo description. Require both the
stereo mode and the L/R-only group mask of table A.27. Match ID, rate,
compatibility level zero and pre-virtualization against a single TOC
presentation containing one channel substream. Use the declared stereo
grammar for that element. Keep the complete TOC version in the result.
The supplied text gives no precedence rule for this discrepancy. This
is an explicit recovery experiment. Successful parsing cannot prove
the semantics of version 2. The informative flag has no effect.

For raw streams with no description, ac4 decode --dsi-from requires a
local MP4 companion and first checks the entire ordered sequence of raw
AC-4 payloads for byte equality. Neither filenames nor tag data are used
to infer a relationship. Only the description transfers. The raw
timeline retains its own duration and does not inherit container edits.

### Transport recovery

The strict path keeps II E.2–3 container sync validation. Five samples in
the additional corpus advertised every frame as independently decodable
despite dependent TOCs. Offer an explicit override for that mismatch
only. Preserve all range, rate, time, first sync and size checks. No
changes to the input. At a known raw boundary skip a bounded ID3v2.3 or
v2.4 tag by its synchsafe length, including a validated optional footer.
No tag payload is interpreted. Raw recovery checks sync words, CRC when
present and TOC syntax before accepting a candidate. Limit file size,
retry count and cumulative CRC work. Count at most 64 inferred losses
between nonzero counters at a stable rate. Do not assign a missing length
to an ambiguous reset or to unexplained trailing bytes.

### Media intervals

II H.1.4 permits either a single EditListBox or compensation before
encapsulation. Do not invent a priming count or subtract a transform
delay in the absence of a list. Retain a single nonnegative edit at
normal playback rate. Convert media time from mdhd ticks and edit
duration from mvhd ticks, requiring exact base-rate sample boundaries
and an interval inside the track. An mvhd tick is often 80 samples, so a
writer that rounds a duration up ends just past the last sample. Trim an
overrun shorter than one tick and refuse a longer one. Use the existing
local ISO box reader.
The separately referenced ISO document is absent. Reject gaps, reverse,
multiple edits, non-integral boundaries and unsupported versions.

### Exact slices and recovery

I 5.5–5.7, II 5.9, 5.11, E.3 and H.1.4. The requested coordinate counts
output sample times from the beginning of the edited interval. Apply any
explicit leading and trailing cuts inside it. Preserve integer phase,
transform overlap, queued controls, panner and filter histories by
replaying from the beginning or restoring a complete decoder checkpoint.
A marked sync point alone does not reproduce an arbitrary accumulated
filter history exactly. During sequential in-memory playback, refresh
the rolling checkpoint every 16 units. A jump uses the [requested
unit](#discarded-output-and-exact-replay) instead. Continue from the
current block when possible.
Expose the additional replay count. This favors exact output over bounded
cold-seek latency. Return only the declared media interval, with zero fill
in the unused part of a caller block. No invented tail or implicit trim.

In explicit recovery mode, for an identified gap or malformed payload
fade the last valid sample to zero over 64 samples. Stay silent until the
next independent access unit and fade in after resetting state. These
are local continuity choices. Do not hide unsupported configurations.
The test program uses a single audio group and a constant base clock.
Decode and preparation allocate off the audio thread. The prepared
reader only copies existing floats and fills the destination remainder.

### Efficient high frame rates

II 5.1.3, 6.3.2.1.3, 6.3.2.4 and 5.11. Checked table 18 and
figures 7 and 8 on pages 56–57. Timeline groups two or four transmission
units into one audio frame. Require an exact first boundary and equal
substream counts. Concatenate in substream order, preserving the first
TOC and unfragmented presentation metadata. Accept zero-size pieces.
The sum of transmission durations determines the sample interval. Use
the codec unit ordinal for the five-phase converter. Keep the first
transmission counter for spectral state. Refuse partial or discontinuous
groups. This path is available via Timeline, including ac4 decode.

### Multiple channel substreams

Part II 6.3.2.2 tables 53 and 54 give roles. Part II 6.3.3.1.22–27
defines gain persistence and the least speaker superset. Use the dB
conversion for amplitude and divide by the number of audio substreams
after rendering as in 4.8.4. A missing gain block defaults to unity.
Only an explicit keep flag propagates the preceding block. Part I
4.3.12.4 gives the three main gains and clockwise azimuth. Part II
4.8.3.17–19 and 5.10.2.1–3 describe the placement of dialogue and
associated audio. Interpolate in angle using the two adjacent horizontal
speakers, wrapping at the front. For three front speakers use the same
front anchors as the larger configurations. This is an interpretation,
since table 33 omits 3.0. Use the group gain and pan block at the QMF
control delay. The default dialogue user adjustment is zero dB.

This path handles full channel layouts through 7.1 and 7.1.4 with
ordinary horizontal surrounds. It rejects object groups, isolated
enhancement, extra bass or screen arrangements, mixed rates and dynamic
range processing. Channel count and group roles must stay stable.

### Block transfer

Local playback engineering. Preparation may allocate and belongs entirely
on a worker thread. A prepared span can be read directly or sent through
a fixed-capacity single-producer, single-consumer ring. The producer
alone advances the write counter after copying samples. The consumer
alone advances the read counter after reading. Each publishes with a
release store and observes its counterpart with an acquire load.
Unsigned counter subtraction and a power-of-two capacity preserve
distances across wrap. The block entry points only transfer whole
sample times. Silence fills a short final block or underrun. A partial
offer retains unaccepted input with the producer. Lifetime management
and discontinuities must be coordinated outside these calls.

### High-rate timelines

I 5.4 expressly excludes QMF tools for high sampling frequency content.
This rules out running the 64-band chain at the multiplied rate. Carry
the high-rate inverse transform directly into the converter. There is
no invented high-rate QMF history or metadata delay. High-rate
alignment against an external encoder remains unverified. Global
loudness adjustments and PCM downmix remain available. Requests for
QMF dynamics or dialogue processing on such streams fail explicitly.

Use I tables 83, 104 and 105, II 5.11 and II 6.2.1.6. The grouped
high-frequency substream has its own index, distinct from audio and
presentation metadata. Multiply the rational frame duration before
rounding at each phase. In particular, twice the difference of floors
at 48 kHz can differ from the correct count at 96 kHz. The nominal
media edit uses the base clock, while caller skips and lengths use
actual output sample times. The 192 kHz tests for indices 10 through
12 use the allowed two half windows, with one shared group.

### Variable decorrelation count

II 6.2.5.1 and 6.3.6.1.1 signal the count in each A-JOC payload.
II 5.7.3.6 names the dry, wet and input matrix indices separately.
Preserve those indices and the ongoing ramp when a change alters row
strides. Preserve common filter histories. Added rows and columns begin
at zero, since the text specifies no history for a newly introduced
decorrelator. This initialization remains an interpretation.

### Multiple object elements

II 6.2.1.6, 6.2.2.4, 6.2.8.3–4 and 6.3.9.4–5 separate direct
objects in the group-wide metadata from each A-JOC substream's own
matrix and property sequence. Decode the direct substreams together
and each coded substream with a separate history. Each uses the same
common timing unless the element supplies its own. Preserve the
substream order on raw output, including the established LFE position
in each element. Return each layer's object properties with the original
element ordinal and the corresponding output columns. For speaker
tests, render independently timed layers first, then add the resulting
group contributions. This group entry point applies no presentation
gains. It is capped at 32 substreams and 128 signals on each side.
The converter now allows the same maximum raw width.

### Alternative metadata records

II 6.2.2.3 and 6.3.3.1.1–15 identify presentation targets and map
each stream to an active flag and a one-based set number. Keep names
as bounded byte strings. A terminated label or a complete sequence of
chunks replaces the previous label. Table 67 orders the four target
bits from the first transmitted bit. Reject ambiguous automatic choices.
The correction fallback of II 4.8.5.4 table 17 applies only to gain,
not to the selection of a metadata set.

For each single-substream property reader, II 6.2.8.3, 6.2.8.12 and
6.3.9.4 specify a bank of alternatives after the ordinary object
blocks. Preserve previous sets for b_keep. Common entries expand to
one entry per object before refinement. Replace gain and position
only on returned updates. The prediction history always retains the
ordinary object properties. Clip the signed Z coordinate after adding
the fine displacement, as printed on page 188. A negative coarse
coordinate with a positive fine displacement distinguishes this rule
from multiplying the entire expression by the sign.

- ObjectProgram, DirectDecoder and CodedObjectDecoder use II 4.8.3 table 7, 6.2.2.2–3, 6.2.8.3 and 6.3.9.4. For alternatives the group contains timing and common fields. Each direct signal set reads properties after its own metadata prefix. The downmix and upmix of a coded signal set have distinct histories. The caller chooses an enabled presentation by ID when the choice is ambiguous. Only the prefix through the targets is needed from the presentation here.
- II 4.8.5.4 table 17 uses powers of two. The test speaker renderer uses 2D for 5.1 and 3D for both height configurations. The latter extends the table by analogy to 9.1.6. It applies a constant correction to each rendered frame. Transients between changes in filterbank-domain gain remain unverified. Raw columns retain the underlying signals. Their metadata records the selected properties and activity for a subsequent renderer. Automatic selection requires one target for that device. Explicit indices are zero-based.

### Companding and scale

Rechecked I 5.1.3.2, 5.5.2.2, 5.7.3.2, 5.7.5.2 and 6.2.9 table 212.
Page 198 gives a positive level exponent 7/13 and gain multiplier
2^(20/13). Multiplying every QMF input by a positive constant c
multiplies an enabled output by c^(20/13), and a disabled, unaveraged
output by c. Thus an unknown input calibration before this operation
cannot in general be repaired by adjusting a single final PCM gain.
The saturation note after pseudocode 64 allows overshoot but gives no
numeric value for 100 percent. I did not introduce a conversion factor.

### Main, dialogue and associated audio in version 0

I 4.3.3.3.4 table 85 and 4.3.12.4 tables 158a and 159 distinguish
the roles and gains. Checked I pp.119 and 269 visually. I 6.2.16
prescribes the main speaker set and a sum, including a 0.5 gain to
each stereo output for a centred dialogue signal. Interpolate linearly
between those three specified stereo weights. Keep equal-power
interpolation for associated mono. Retain the signalled pan and main
attenuations over missing updates. Reset the dialogue limit on
independent frames. Read substream metadata in the order set by the
presentation. A default music decode applies no output target.
With a user reference level, use the decimal exponent in I 6.2.16.0.
Skip that levelling on both music and dialogue when their dialnorms
differ. An associated stream has its own reference level. For display,
II table 16 selects the dialogue level in configurations 0 and 3.

II 4.8.3.17–18 also provides independent user adjustments for dialogue
and associated streams. Apply at most the transmitted dialogue maximum.
The mute setting is negative infinity. Keep II 4.8.4 averaging for
grouped version 1 presentations and the I 6.2.16 sum for version 0.
The generated tests cover mono additions and three dialogue directions.
Dialogue tracks with more than two channels remain unsupported.

### Hybrid dialogue signal routing

I 5.7.8.1, 5.7.8.6–9 and II 4.8.3.15. The isolated channel element
is processed by its own transform, extension and analysis bank. Share
the last six slots of delay between extension and explicit alignment
before combining the signals. A full-resolution hybrid transmits one
waveform per parameter subset in channel order. The independent mode
places those columns on the selected diagonal. The cross and mid forms
take one waveform in the first column. Apply the enhancement matrix
once, on the main substream, before synthesis. A dry render omits the
waveform contribution. Neither mode adds a separate speaker for it.

I table 85 and II table 53 include the enhancement substream in
configurations 1 and 4. For version 1, II 6.2.1.3 on p.115 signals two
or three group references but only one or two rendered group gains.
The associated group takes the second gain in configuration 4.
II 6.3.3.1.13 counts the enhancement stream toward the total so use
that count in 4.8.4. This interpretation lacks an external example.
The extra two-gain test failed before separating these counts.
The hybrid path accepts one audio element per group. It does not run a
second DRC stage. The independent test uses synthetic low-bin sums with
a 6 dB limit on a 9 dB request and both partial and full waveform shares.

### Real-time loudness and advanced dialogue metadata

II 4.8.5.5 uses decimal dB, unlike the binary gain for dialnorm in
I 5.7.9.3.3 or the target correction of II 4.8.5.4. Rechecked pp.52 and
169 of II visually. The earlier path used the latter conversion in
all three places. The new test measures the logarithm of the resulting
complex magnitude over every possible real-time correction code.

II 6.2.2.5 and 6.3.3.1.17c–h give the advanced dialogue compressor
times, ratio, signed threshold, gain and reset behaviour. Interpret
the threshold relative to the dialnorm minus the decoded real-time
gain in dB. Carry the previous parameters across dependent frames and
recompute the absolute threshold at each update. A dependent frame
without the element retains the last controls. The syntax refers to
default configuration values without supplying their numbers. Leave
an absent configuration empty and expose the fields for inspection.
The clauses provide no complete detector or transfer algorithm.
A request for dialogue processing on this path is explicitly rejected.

### Packetized captures

II annex D.2.1–4 and I annex G define the sync payload, packet boundary,
private stream identifier, permissible grouping and buffer bound. As
with the ISO media reader, the conventional transport and PES headers
use general container knowledge. No external multiplexing specification
or descriptor registry was available. The independent packet writer
in tests/ts.cpp models 188-byte transport packets, also wrapped in a
four-byte M2TS timestamp prefix or a 16-byte outer parity suffix. The
outer bytes do not participate in payload or duplicate comparisons.
The file reader caches at most 256 KiB per pass and retains its own
previous packet per active PID. The reader fixture places a split PMT
and duplicate PES on opposite sides of successive cache refills and
locates a small sync stream above the former whole-file ceiling.
The candidate list reports PIDs of clear private streams starting with
AC40 or AC41, even in captures with no usable programme information.
Require
complete consecutive payload packets, declared nonzero packet sizes,
a whole number of sync frames per PES, valid frame extents, CRC where
present and a readable TOC. A repeated identical transport packet adds
no bytes. A changed packet with the same payload counter fails.

Optional edge trimming resynchronizes within the first packet, discards
unpaired lead and tail fragments, and waits for an independent TOC.
The tool reports discarded PES fragments and skipped dependent frames. Interior damage is not silently skipped.
Presentation timestamps, clock recovery and live input remain outside
this diagnostic extraction. The independent packet writer exercises
all first fragment sizes including a split PES header, adaptation-only
packets, duplicate and interleaved PIDs, and multiple sync frames.

The service index uses general MPEG-2 Systems and DVB signalling
knowledge, tested with synthetic sections. On PID 0, assemble the
current programme association table across all section numbers in one
version. Programme 0 refers to network information. For each numbered
programme require its map on the indicated PID and a matching
table_id_extension. Check the section CRC-32/MPEG-2 residue including
the transmitted word, using polynomial 0x04c11db7 and initial value
0xffffffff. The fixture generator instead divides a complemented
leading word and zero-extended message by the full polynomial.

The map reports private PES entries (stream type 0x06) with an observed
sync prefix, a DVB extension descriptor (0x7f, extension 0x15), or
the registration bytes `AC-4`. The descriptor markers are evidence
only. Do not use the embedded TOC or assume that a declared PID carries
usable audio. Language descriptor 0x0a records belong to the elementary
stream. They do not identify individual AC-4 presentations. Programme
selection requires a unique observed payload matching the requested
programme and optional language. A changed association or AC-4 route
makes the capture ambiguous. A direct PID selection remains possible.
No service name decoding, parity correction or automatic PID switching
is attempted.

### Reserved dialogue pan codes

I 4.3.12.4.9 and .13 prohibit codes 240 through 255. II 5.10.2.3
defines the defaults when the field is absent. A frame with a present
but reserved value is malformed. The normal path still rejects it.
When explicitly requested, take the absent-field defaults only on
the affected dialogue channels. Leave all valid fields unchanged,
report each replacement in the measurement path, and keep normal
strict processing for associated panning and structural errors.
The coded mono dialogue streams in 05a57e07aff9 start with value 255.
Independent decode of each of the seven audio elements succeeded on
frame zero. The failure was confined to the three dialogue metadata
prefixes. This is recovery and does not verify the intended placement.

The transport comparisons use the output of transportExtract.
Two
separate whole-file passes on the version 2 stream used the same
version 1 DSI, after raw payload equality was verified. They compare
container handling only. Each object probe processed complete frames
one at a time with ObjectProgram, accumulating sample count, sum of
squares and peak instead of writing an unbounded result.

### Output-specific correction fields

II 6.2.2.3, 6.2.9.1–2, 6.3.3.1.27–31, 6.3.10.1 and 4.8.5.3.
Checked II pp.150 and 171 visually. Follow the conditional order of
the fields, including the distinction between core and full output.
Object metadata has a common timing bit and a gate for the layout
values. A caller supplies the inferred core mode after checking all
audio elements. A 9.X.4 correction is carried only under that gate.
An absent update preserves the preceding correction. Code 31
explicitly replaces it with zero dB. Use the binary gain exactly once
at the requested speaker output, excluding intermediate downmixes.
There is no defined correction for 9.1.6. The first matrix tests ended
before the core fields. Their writers now include the three presence
flags for immersive inputs. The core metadata is exposed separately.

### Selecting whole object presentations

Part II 4.8.3.19 and 4.8.4, pages 50–51, and 4.8.5. The denominator
in the speaker sum counts audio substreams, including a separately
coded LFE element but excluding ancillary metadata. A multi-object
element is one substream. Each group contributes its scaled speaker
signal. The final loudness correction uses the 5.X or 7.X.4 entry
where applicable. A 9.X.4 entry does not describe a 9.1.6 output.
Unrendered columns retain their individual levels. The reported layer,
group and column indices associate the signals with their properties.
Read only the selected presentation for each child, since another
presentation may share the music while describing other targets.
Reject incompatible metadata or a change of group membership.

### Core A-JOC and dialogue

Use the first metadata section of adaptive A-JOC for core decode
under II 4.8.3.4. Still read both sections to check the full payload.
Use the static channel map for a fixed 5.X downmix. Follow 5.7.2.1
for the full-band permutation before core dialogue processing and
keep the original bass separately. For a core speaker mix of static
elements read the relevant core correction. Explicit core selection
is fixed for a stream.

Checked II 5.8.2.3–4 on pages 96–97. In pseudocode 22 the guard
on a multiplicative enhancement factor above unity would disable
all small additive core boosts. Use the explicit additive matrix
equation in 5.8.2.4 instead. Interpolate the dry coefficients on
the signalled grid, and multiply the selected object estimates by
the excess linear gain. Interpolate the second matrix from the
previous downmix to the transmitted one across the whole frame.
Store previous rows by object identity, initializing unknown rows
to zero. Wet coefficients do not enter either calculation. The first
test assumed a settled boost before the initial ramp had crossed
the synthesis memory. Check steady gain after a further frame and
check the first ramp independently, slot by slot.

### Relative object levels

II 4.8.3.17–18, 4.8.5 and 5.8.2.5, pages 50 and 97. Apply the
position coefficients in dB before rendering. For linear amplitudes
this means raising the centre and front factors to the two indicated
weights. A muted factor with zero weight has no effect. Use the
signed vertical coordinate as printed, including below the listener.
Calculate a new route at each position key and interpolate to it in
the speaker domain. Supply a key at the old position when only the
level changes. Use the appropriate L, R or C scale for anchored beds
and the common scale alone for LFE or ISF. Associated groups instead
receive the associated user gain. Apply the relative presentation
level to a rendered sum only. Unrendered tracks retain individual
levels, including any explicitly requested dialogue gains. Use the
dialogue flag and limit in the audio prefix, without a channel map
for object substreams. The relative dialogue adjustment and the
enhancement are separate operations with separate caps. A-JOC
enhancement continues to use the matrix procedure.

### File verification

The `ac4 verify` command checks self-consistency. Read
the output clock in chunks of 65,521 sample times. Save three
4,139-sample windows (or the whole file for shorter inputs) from
the first pass, starting at zero, one third of the available start
range, and the last possible sample-aligned position. Compare a
second read at each start byte for byte. Check the extra zero sample
on a short block and an empty read at the exact endpoint. This
checks self-consistency across access patterns. For a numerical
check of the statistics the test reads float output separately.

### Full S-CPL gains with A-SPX

II pages 46–47 and 64, table 23 followed by tables 10–11.
The non-extended transform already supplies its gains. In the
extended branch table 23 first produces unscaled inputs, then the
high-band envelopes are reconstructed. Apply the gains at that
output. An earlier silent fixture concealed omission of this second
step. Drive the centre and first three pairs with the same nonzero
coefficient and keep the residual pairs silent to distinguish unity,
root two and double gains. The LFE is excluded.

### Immersive core decode

II 4.8.3.11–14, 5.3.3.2, 5.4 and 5.6.3.5.3. Checked pages
46–48, 64–65 and 77–79. Output the first seven signals in
L R C Ls Rs Tsl Tsr order with optional LFE last. The simple
path applies a factor of two to those seven time-domain signals.
For the extended path apply the factor in QMF, after A-SPX.
Square brackets in table 8 denote the first envelope of a pair.
For the wide front use that first envelope with the original L or
R signal. Apply the table 9 postfilter starting at the crossover.
Bypass A-CPL reconstruction when in reduced mode. The bass signal
keeps the same time alignment and bypasses all these gains.

Pseudocodes 12–14 specify a different A-JCC operation in core mode.
Use two decorrelator inputs per side. At each endpoint the three
derived rows sum to unity per input with cancelling wet terms.
Derive the height row by subtraction from this sum. During initial
interpolation from zero weight each input by its own progress. The
two parameter counts need not be equal. As in the full decoder,
preserve the old mapping while interpolating each derived response.
The bitstream's ajcc_core_mode is a choice within each decoding
mode, separate from the caller's request for reduced output.

### Speaker identity at the channel renderer

Part II 5.3.3.1 and 5.6.3.5.2 carry the front heights before the
back surrounds. Tables 38–43 index the horizontal speakers before
the heights. The isolated matrix tests used the matrix order and
missed that the caller had passed the carrier order. Permute the
pairs on entry to the enabled speaker renderer. Preserve the
decoder order for dry PCM and when embedding a seven-channel
element or panning a mono element in a larger program. Verify all
four single-element layouts with separate basis vectors. Also
check one mono rear placement and a complete embedded 7.0 signal
against analytic per-channel PCM.

### Core output gains

Part II 5.10.2.6–7 tables 44–46 (pages 107–108) and 6.3.10
table 130. The reduced signal pair occupies the top side positions.
Apply root two in addition to the transmitted rear or height factor
where the table specifies plus three dB. Use the front-height
destination for the single core height pair in the 5.X reduction.
Pass bass unchanged before the layout-wide level. On a stereo
request bypass the intermediate correction and use the core stereo
correction. Without a speaker request retain the seven core carriers
and the optional bass. A relative dialnorm target still acts on all
present elements.

### Immersive dialogue matrices

Part II 4.8.3.15–16 and 5.8.2.1–2, pages 48–49 and 92–95.
Select the second parameter data when simulcast is present and
reduced output is requested. Tables 13 and 15 otherwise use
ordinary enhancement except for 9.X.4 using parametric A-CPL or
A-JCC. In 22.2 table 15 calls the front pair Lscr/Rscr, absent
from table 21. Use the L/R pair next to centre in that mapping.
The first two input columns there are bass, which bypass enhancement.

In the two wide parametric cases preserve the three QMF inputs
before coupling and add a product to the three reduced outputs.
Pseudocodes 19 and 21 specify coefficients per parameter set.
The left and right updates can be independent. Interpolate products
for a smooth grid. For steep changes interpolate dialogue parameters
alone, switching the multiplier on each signalled slot. This is
the piecewise limit of pseudocode 20, including first- or last-slot
changes where the written divisions have zero denominator.

The A-CPL equation on page 95 concatenates a three-column residual
with a three-column identity, but shows only three input rows.
Using a six-row operand as on page 92 preserves the unchanged
reduced output in the identity columns. Use the pre-coupling
signal in the first three rows. This interpretation, including
the scaling of that signal, needs independent verification.
Apply DRC to the active output. Only the first seven channels and
any final bass contribute to the reduced side-chain estimate.

### Version 1 compatibility

II 4.6 tables 4 and 5 (PDF p. 37) require both direct version 0
presentations and the config 7 wrapper. Select the presentation grammar
separately from the audio grammar. II 6.3.2.5.4 and the metadata syntax
for sus_ver zero put a DRC block before dialogue even in the wrapper.
II 4.8.6 selects presentation DRC when available. Consume the older
block using a separate history, without applying either gain twice.

### Auxiliary metadata

I 4.2.4.4, 4.2.14.14 and 4.3.15 (PDF pp. 34, 70, 134–136)
supply envelope syntax. Table 18 exits at a five-bit zero ID, while
4.3.15.1.1 also requires zero config and size at the end. At the
declared boundary accept either a bare ID or the additional six zero
config bits and nine zero size bits. Skip byte alignment only. Offsets
and durations may extend beyond the frame. Reject unsupported codec
data and bound the record count at 4,096 per envelope. Table 174
defines no positive ID. The reader skips unknown bodies and reports
their count without interpreting the external registry. References
in one selection must be distinct from the selected audio, high-rate,
presentation and object metadata payloads.

### Three-channel dialogue

I 4.3.12.4.14 and 6.2.16.1, II 6.3.8.5 and 5.10.2.3. Checked
I tables 159 and 216 on pp. 120 and 269. For SIMPLE, coding config
one and a nonzero selector, the two tracks are indexed before joint
synthesis. Keep the third track in the synthesis history so it can
be selected again. At the corresponding delayed control frame omit
the track numbered selector minus one, then use the two pan values
in increasing track order. Without a selector or explicit pan pair
use the normal three-channel matrix and L, R, C embedding. The text
does not give an association of an explicit pan pair with three
outputs for selector zero. Reject that case and transitions between
ordinary matrix output and separated tracks.

### Conventional speaker outputs

I 6.2.17.5–9, table 219 on PDF pp. 271–272. II 5.10.2.4–5,
tables 35–43 on pp. 104–107. Use the part specified for the
presentation when handling mono. The first part cascades through
stereo while the second embeds mono in the centre. For 3/4/0
combine back with side for five-speaker layouts. 5/2/0 and 3/2/2
are separate layouts in table A.27, outside the usual rows of
tables 35–43. Preserve a matching front height pair if present
on output. Otherwise use the five-channel intermediate of I
table 219, with the front or surround base signalled in the TOC.
Never substitute a wide speaker for a screen speaker. Apply the
layout correction once and pass LFE last. A stereo input's even
width does not imply LFE.

### Channel groups together with objects

II 4.5.1, 4.8.3–4, 5.2.4, 5.10.2 and 6.3.3.1.27–28. Checked
table 21, table 71, pseudocodes 25–26 and table A.27 on PDF
pp. 62, 171–172 and 214. The type restriction is per group.
A presentation combining channel and object groups has no single
full channel mode. Establish the core independently and use the
individual channel modes for speaker placement. Keep the underlying
carrier order for raw output with separate labels, including two
bass feeds for 22.2. None of II tables 35–43 defines a 22.2 input
row. Decline that speaker conversion.

For mixed speaker output, align horizontal, height and bass feeds to
the order used by the object renderer. On the experimental 9.1.6
bus, keep wide feeds when available and use the 7.1.4 reduction for
a bed with screen feeds. Screen and wide positions are different.
Keep the additional two top-side feeds silent for a four-height bed.
Apply group weighting, attenuation and layout correction once at the
program level. Validate the group type across frames before carrying
over the per-element synthesis and delayed controls. Alternative
targets for a mixed channel and object program, high sample rates
and reduced immersive beds in these mixed programs remain excluded.

### Controlled splices and dependent capture heads

I 4.3.3.2.2 and 6.2.19, PDF p. 272. A zero sequence counter on
an independent frame starts a fresh synthesis and metadata state.
Keep the fractional position of the continuous output clock. A
controlled splice needs no damage-recovery option or fade. Test
a nonzero first sample against a separately calculated inverse
transform. This verifies reset, without claiming inaudible edits.
For captures that start with dependent frames, strict mode still
rejects the initial segment. On explicit recovery, establish the
width at the next independent frame and preserve elapsed time as
silence. Refuse a capture without an independent frame.

Part II table 23 on p. 64 calls the outer pair for five front channels
Lw and Rw. Preserve those labels on columns 11 and 12. The first pair
is Lscr and Rscr. This corrects labels in the mixed-program API. No
waveform or speaker matrix changed.

### Optional seek preparation

Snapshots are an implementation choice. II annex E identifies random
access points. Independence does not restore an arbitrary preceding
overlap, decorrelator, resampler or delayed gain state. At a cost of
up to eight additional decoder copies and a preliminary forward scan,
retain the complete state every ceiling(N / (points + 1)) access units.
The initial decoder covers the first interval. Each later snapshot
also retains the just-decoded PCM. Consequently at most interval
minus one earlier units must be decoded for any target after successful
index preparation. This bound excludes time spent building the index.

### A-SPX time masks across a variable right border

I 5.7.6.5.2–3, p. 231, establishes QMF slot zero as the start of
the time mask. This resolves the earlier question about wrapping.
Carry frequency additions and generated tones past the right edge
without applying a time mask. At the next output frame apply its
time mask from slot zero, using the previous high-band span and
the delayed waveform samples. Do not modify companded low bands.
Tests alternate the mask at each frame, keep an adjacent frequency
addition active, and cover every nonzero offset with both strides.

### Multistream direct gains and dialogue

I 6.2.12–16 applies enhancement and DRC before synthesis and mixing.
II 4.8.3.15–16 and 4.8.6 put direct gains on the present channel
signals and compression curves on the final mixed presentation.
Use separate overlap, dialogue and gain histories for each audible
element, with the program channel configuration when decoding the
shared DRC groups. A mono feed is the centre in a larger layout
before panning (I table 168 and II table 69). Keep a separate embedded
gain reader for compatibility metadata. Do not apply program level
correction to both the element and the sum. For a grouped presentation
with dynamics enabled, align all audible elements to the same six-slot
boundary and sum them as complex QMF samples. Use one synthesis bank
per output even on frames with no active curve. The other choice,
switching back to the element synthesis banks, loses filter memory.
II 4.8.6 explicitly permits measuring the signal at the output of
loudness correction. Use this mixed signal as both inputs to the
compressor, retaining I 6.2.13's pre-enhancement detector on the
legacy path. A nonflat curve still requires a caller-supplied scale.
Test scales deliberately put a known tone on either outer plateau and
do not supply an estimate of the decoder's absolute level.

### Synchronized companding with unequal envelope boundaries

Rechecked I 5.7.5.2 on pp.198–199 and I 4.3.9. A synchronized group
uses the gains of all M channels at a given time. The syntax allows
separate envelope grids in a stereo pair. The equations assume a
single time interval and do not explain differing borders. Use all
M unmodified inputs over the union of the intervals for the detector.
The inputs are available through the maximum three-slot A-SPX lookahead.
Apply each gain only to the part owned by that channel's envelope.
The previous frame already owns its overhang. For a held gain, take
one mean over this union to retain a single value for the synchronized
group. Independent per-window averages could give the two channels
different gains at the same instant. The held-gain interpretation on
unequal borders remains unverified against a conformance stream.

### Several high-rate channel elements

II 6.2.1.6 locates an HSF index after every channel element when the
group carries additional spectral data. Verify exclusive ownership of
each base and high-frequency payload in the selected mix. I 5.4 and
6.2.5.2 exclude QMF processing in these streams. For a common decoded
clock, apply the II 4.8.4 group weights and divisor to time samples
at that rate and then convert the complete mix. Use no QMF metadata
delay. Preserve one overlap history per element. The two speakers
of a linked pair and two mono elements have distinct syntaxes. Tests
use the latter in both a common group and two distinct groups. No rule
is assumed for synchronizing unequal sampling multipliers. Reject these
and combined HSF and multiplied presentations.

### Partial-frame route validation

II 5.1.3 places the complete presentation in the first transmission.
Using a later part of a different route would silently combine syntax
and samples from different sources. Require compatible routes for the
presentations reassembled with this transmission fraction. Check the
presentation and index mapping as well as channel mode, multiplier,
classification, presence and object layout. Exclude independence
flags, bitrate fields and serialized language bytes from equality.
This is an input consistency check. Unrelated fractions need not match.

### Embedding channel groups by speaker

II 5.10.2.1–3 and 6.3.3.1.27 require the smallest channel layout
covering the participating audio channels. Checked table 56 on p.160
and A.27 on p.214. Keep the three different 7.X arrangements distinct.
A simple maximum of the channel counts would confuse rear, wide and
height pairs. Form the union by speaker identity before choosing a
layout and map its columns back to the carrier order. Mono plus stereo
is the specified stereo exception. An actual 3.0 element retains its
centre. Use the main mode for a legacy mix. Apply centre and front
attenuation by name even when the bass feeds precede the main speakers.

II table 23 names the outer 9.X.4 pair Lw and Rw. Table A.27 puts
the associated carrier pair in L and R for the 9.X.4 speaker layout.
Retain the table 23 labels for raw tracks and use A.27 for embedding.
An input requiring both separate wide and screen pairs has no common
listed mode. Reject it. Table 33 describes the 5, 7 and 9 base
horizontal speaker sets. Use the 5-speaker subset with front heights,
insert the wide pair at ±60 degrees in the five-front 7.X case,
and use the nine horizontal positions for panning onto 22.2. The
latter two choices lack a dedicated row in table 33. These routing
interpretations need labelled external stems.

### Loss within an efficient high-rate group

II 5.1.3 requires all fragment positions. A single missing fragment
invalidates the whole audio frame even when some other fragments are
empty by design. In explicit recovery only, retain the sum of the
transmission durations and skip all incomplete units. Check the residue
and fraction on surviving headers. Use the initial capture recovery
logic to establish the width if the first group is damaged. Resume at
a complete independent frame, with the original fade policy. Unknown
leading or trailing durations cannot be reconstructed from this rule.

### Synchronized elementary streams

II 5.1.2 and 6.3.2.2.7. The standard leaves stream discovery outside
the decoder. Require a caller-declared synchronized set. Check equal
clocks, counters, program identifiers and presentation compatibility.
Use the same enabled presentation ID, or the same position when no ID
was transmitted. Within that presentation match the ordered groups
by audio type, channel and object configuration, sampling multiplier
and content classification. Require a single owner for each group.
Identical presentation metadata can be repeated. Decline conflicting
copies. A donor frame retains its original TOC because an A-JOC header
may point to common metadata there. Relocate indexes and byte and bit
positions in an owned buffer, leaving source bytes unchanged. Enforce
16 inputs, 4,096 substream slots and 16,777,215 bytes across the set.
Version 2 bitstreams with a version 1 presentation, single-rate units
and intact synchronization are supported. The timeline accepts a
single raw partner and checks pairing before synthesis. Service
discovery and timestamp alignment are unverified.

### Edited media time

Part II H.1.4.2 permits a single EditListBox for delay compensation.
A box is distinct from the entries it contains. Use the conventional
movie interpretation for the supported subset. Durations are on the
movie clock, starts on the media clock, and media time −1 inserts
silence. Require rate one, exact sample boundaries on the base clock,
at most 4,096 entries and an expanded duration within the track budget.
Repeat or jump within the same decoded media history. Applying a reset
at the edit would change the beginning of each repeated range. Apply
user trims last. The external CMAF specification was unavailable.

### Changing a presentation on a worker

Part II H.2 and H.3 describe access points and alignment between
switching sets. They do not prescribe a fade between two presentations
of one file. For an explicit cut, reconstruct the requested samples
of the new presentation with its own history. Require the same sample
rate and duration. Retain prepared samples from the old selection and
let the consumer coordinate the cut. Rebuild on the worker to avoid
reusing an old channel count, predictor or selection in a saved state.
This makes no claim of seamless switching between CMAF tracks.

### Immersive channel presence in a mix

Checked Part II pp.160–161 and 172, tables 57–59 and 72.
6.3.2.7.1 permits omitting silent channels. Keep decoding for
history and suppress their contributions in the channel mixer.
Disjoin the rear and centre flags. For table 72 use the greatest
number of pairs signalled. Combining codes 1 and 2 still gives a
single pair of side heights, carried in the front pair of the sum.
When a four-height source is present, project the side heights
equally onto front and back with unit power, as in the speaker
renderer. Use the actual side heights when embedding in 22.2.
This projection is a rendering choice under 4.8.3.19. For syntax
count only elements carrying flags. Keep unflagged contributions
such as a separate centre when rendering. Require a stable element
layout and presence across a continuous selection.

### Mixed core bed and objects

Part II 4.8.3.11–14, 4.8.3.19 and 4.8.4. A reduced channel bed in
an object presentation retains its centre, sides and top sides.
Expose the seven core columns and optional bass in the raw mapping.
For a speaker mix, use the core matrix before adding the other
components. When the layout lacks side heights, project each to the
front and back height pair with equal power. This last choice is a
renderer policy. Apply presentation gains once to the combined output.
Count the original carriers toward the decoding input limit.

### Presentation gains across consecutive audio units

I 4.3.3.5.3 and 4.3.3.12.4 describe consecutive substreams.
II 6.2.2.3 signals one drc_frame per presentation substream.
II 6.3.3.1.21 extends I 4.2.14.5. Use I table 169 on the duration
of that single gain set, verified on p.131. This differs from
reading the same differential packet separately for each unit, which
can leave unconsumed gains and repeat a reset. Carry an offset into
the full set. A 384-sample element may start midway through a
256-sample region. Keep the audio metadata and any legacy embedded
gain sets at their respective unit rates. Real examples with such
multipliers were unavailable.

### Grouped channel cores

II 6.3.3.1.28 table 71 and pseudocode 26, 4.8.3.16 and 4.8.4.
Keep the full mode for the presentation syntax, direct DRC channel
groups and carrier decoding. Pack the surviving seven signals and
optional LFE in both time and QMF processing. Combine same-layout
cores with one another and lower conventional sources. Merge the
two side-height carriers independently of their original column
choice. For a single final matrix require equal rear and height
presence among the cores. Apply its correction only once. Decline
larger extra beds for which a core routing choice is unresolved.

### Sparse waveform addition and A-SPX prediction

I 5.7.6.4.1.2–4, 5.7.6.5.2–3, pseudocodes 85–89. Force the
logarithmic envelope to be an exact cubic over the subbands. Include
a correction for the initial three silent slots. This permits a
test without the implementation's fitting or buffer management.
Pseudocode 85 gives a gain with the negative slope. Pseudocode 89
uses its reciprocal. A trial with the opposite sign failed. Compute
covariances from the full artificial signal and project partial
waveform content into alternating columns. Empty positions then add
zero. The result checks the printed equations. An isolated encoded
reference with these settings remains unavailable.

## Full scale and the detector

The scale measurements give two checks.
I 4.3.12.3.8 explicitly ties loudrelgat to complete-programme BS.1770-3
integrated loudness before normalization and DRC. This fixes the physical
reference for these files. Use the external 48 kHz clock, both K-weighting
sections with continuous histories, 400 ms mean-square blocks every 100 ms,
unity front weights, 1.41 for surrounds and no LFE. Add −0.691 to ten
times the base-ten logarithm of the weighted power. Gate first at −70 LKFS
then ten LU below the first gated mean power, retaining the absolute gate.
Discard incomplete blocks. Recompute both gates at each trial unit.
The check uses full programmes decoded here and no external PCM.

I 4.3.12.2.1 defines a reference level in quarter dBFS. It need not
equal the programme average. I 4.3.12.3.10 uses a speech gate. For
example the music file signals −24 for speech and −18 for integrated
loudness. Its dry result at 2^-15 was −18.053 LKFS. At 2^-14 it was
−12.032 LKFS. The 5.1 English voices gave −23.008 and −16.996 against
−23. Use the signalled relative gate where present. Neither a speech
gate nor a partial excerpt can substitute for the whole programme.

Independently the SIMPLE stereo and active LFE ratios to the supplied
half-gain files were 0.99999998 and 0.99998993 times 2^-15. Undoing
that player gain would measure the earlier decoder interface at 2^-14.
That convention puts these programmes about 6 LU above their integrated
metadata. Use the full-scale convention supported by the programme data
and the black-box output. No fitted factor is a decoder parameter.

I 5.1.3.2 and 5.5.2.2 set the coefficient scale and inverse length.
The saturation note allows overshoot. I 5.7.3.2 is linear. I 5.7.6.3.5
uses 64 times a binary power for signal energy and a noise ratio with
offset 6. Neither is a float export scale. I 5.7.9.3.1.1 describes a
level relative to dialnorm. I 6.2.14–15 specify synthesis and resampling.
No explicit integer-to-float divisor was found. The power of two is an
inference for this interface under 4.3.12.3.8, not a claim that ETSI
requires 16-bit output.

I 5.7.5.2 has a nonlinear gain. Express its absolute mean in units of
full scale before the 7/13 power. Retain the same QMF storage scale at
input and output. This is algebraically equivalent to converting the
QMF input, doing the operation and converting back. Scaling only the
final samples leaves the detector too large by 2^15 and the gain too
large by 2^(105/13). This predicts the separate discrepancy on the
enabled voices without choosing an empirical band gain. The same
conversion is required for held intervals and shared gains. The
unaffected bands, bypass path and relative parameters need no change.
Checked Part I rendered pp.108, 115, 142, 187–189, 195, 198–199,
215–216, 256 and 268.

The internal C++ elements and prepared data keep their existing units.
The detector uses the common conversion in its mean. The file writer
and the CLI peak and RMS calculations use it once at the boundary.
Bitstream extraction is byte-preserving. The transform tests
express errors in the original coefficient units by multiplying exported
samples by 32768. Their bounds are unchanged. The detector test starts
with one real coefficient at each of two known levels. For a normalized
mean of one half the gain is 2. For 2^-14 it is 1/64. The first two
test cases also cover bypass, averaging and synchronization.

### Comparison criteria established before band measurements

Use signed cosine, least-squares gain to the reference and residual
relative to reference RMS. Include the actual unit-gain error separately.
Report random substitution by energy. For noise-dominated comparisons
use a screening threshold of 3 dB on integrated octave power in active
intervals, i.e. about a factor of two in energy. Pool at least 100 ms
and 64 independent time-frequency degrees of freedom before interpreting
a noise comparison. For independent Gaussian powers with 64 degrees
each the standard deviation of their log ratio is approximately
(10 / ln 10) × sqrt(4/64) = 1.09 dB. Correlated bins and envelope
changes can broaden it. This is a diagnostic threshold, not a perceptual
or conformance bound. Distinguish noise-bearing frames from isolated
random components. Never infer a noise match from waveform correlation.

### A-SPX envelope power, revised reading

I 5.7.6.4.2.1 explicitly defines the estimate as the average over
squared complex subband samples. Table 192 and I 5.7.6.3.3.0 assign
two QMF slots to one A-SPX slot for the three longest frames. Checked
rendered pp.208 and 220. Pseudocode 90 sums over both slots, then
divides by the number of A-SPX slots. That conflicts with the stated
mean. Repeating identical samples would double their estimated
power. Use the number of QMF samples actually summed, including
the group width in non-interpolated mode. This supersedes the earlier
reading. A constant 3 + 4i patch and zero noise give mean power
25 at either stride. For target 104, pseudocode 95 predicts gain 2.


### Reference measurements

The [pair index](../evidence/pairs.tsv) links each comparison to the
[selection](../evidence/selections.tsv) and its representative.
Group rows when the reference and local excerpt digests both match. Run the
external-clock slice over the first 1,440,000 samples, with no further
trim. Use the first selection, explicit matching stereo descriptions,
or the noted recovery. The speaker mapping is for measurement.

Find the coarse delay by absolute cross-correlation ±8,192 on the
highest-energy 131,072-sample reference window at half hops. Use the
sum of the labelled feeds for the common search. Check channels
individually. At rate 2 the peaks straddle 97 and 98. Check 96 to 98
in half-sample steps on the whole overlap. Compare at the common
minimum of 97.5 for every such programme. At rate 13 check ±1 about
zero. The half step uses a 128-tap symmetric, DC-normalized
Blackman-Harris windowed sinc only in the measurement. Exclude 64
samples at the front and 66 plus the trial's integer base lag at the
end for all candidates. The coarse integer search uses the full overlap. The increased energy after the A-SPX
correction worsens this deliberately misaligned comparison. At the
measured delay both fitted and unfitted errors decrease on every
affected pairing. I 6.2.15 specifies the ratio and recommends good
anti-aliasing. It does not prescribe phase. 97.5 external samples equal
104 internal ones at 15/16. Our filter adds 128 internal samples.
The other delay is unverified. No delay was changed in decoding.

For reference x and trial y, report dot(x,y)/dot(y,y) as gain,
dot(x,y)/(norm(x) norm(y)) as cosine and 20 log10 of the error norm
divided by norm(x). Compute both fitted and unity errors. Silent
columns with zero energy on both sides have no defined fit.

For spectra use periodic Hann windows of 4,096 samples, no DC or
Nyquist. Centre on a coded frame midpoint plus a half-frame transform
overlap and the known alignment, QMF and converter delay. One hop per
access unit, only complete windows. For each band or tool class sum
complex cross-products and powers, then test linear phase at half
sample steps from −1 to +1 about the coarse integer base. Retain
the common-delay error too. The maximum absolute octave power
difference uses bands no more than 60 dB below total reference power.
An incomplete first band ends at 31.25 Hz and the last spans 16–24 kHz.

A local trace counted short transforms, actually used joint bands,
nonzero prediction coefficients, nonzero spectral fill deltas,
companding flags, grid crossover, balance and pointer presence.
A tag describes the coded element at the centre, so adjacent windows
overlap and individual flags are not isolated causes. For extension at
rate 2 the subband width is 51,200 / 128 = 400 Hz. All observed pairs
in an element agreed on crossover. The LFE bypasses extension. For
noise use groups of five successive high-band windows (200 ms),
excluding groups over 60 dB below each channel's peak group power.
Compare absolute level differences to the predeclared 3 dB threshold.
This measures mixed high-band envelopes. No separated noise stem is
available. No active ASF substitution delta was observed on these
representatives. The high-band sample statistics describe the combined
signal only. I 5.7.6.4.3 and 5.7.6.5 include noise and waveform terms.
The printed predictor sign in pseudocode 87 is a control. See the derivation below.

### Reference feed order

The stereo sidecars all say L R. For six feeds the named order is
L R C LFE Ls Rs. The alternate numeric form 1 2 3 4 5 6 has the same
PCM for the labelled English channel check and its alternate wrappers.
For ten feeds the named order continues with Tfl Tfr Tbl Tbr. Numeric
1 2 3 4 5 6 13 15 52 54 agrees with the named raw Holi export byte for
byte in its movie counterpart. Use that correspondence on other files
with the same codes. Zero-based indices into the decoder for comparison
are 0 1 2 5 3 4 for mode 4 and 0 1 2 11 3 4 5 6 9 10 for mode 12.
The latter leaves out two silent rear columns. Checked their summed
square over all 1,440,000 times is zero in the three distinct trials.
The layout is a statement about these outputs only.

I 5.7.7 and I 6.2.11 supply the advanced coupling path. Four distinct
six-feed trials have codec 3 and one has codec 1. Their programmes
differ. This is an observational split, not a way to subtract the
effect of A-CPL. Both variants of the film titled Silent have their
largest waveform errors on the centre feed and much smaller errors
below crossover. No new basis to change its stereo matrix, phase or
external rate conversion was established. Keep the differences open.

### Speaker identities and control time

Part II table A.27 identifies the loudspeakers. The arrays in
`renderOrder` give the local storage order for each supported width.
For six it is L R C LFE Ls Rs. Twelve adds Lb Rb Tfl Tfr Tbl Tbr.
Sixteen adds Lw Rw before Tfl and Tsl Tsr before Tbl. These are the
renderer outputs, distinct from the channel decoder's storage.
The mapping into the earlier unlabelled captures exists only in the
comparison. Inactive columns cannot be identified by correlation.

II 5.9.2 places the second object block 32 units of 32 samples into
frame six. The alternative timing control accounts for 352 samples of alignment, 577 of
bank delay and 384 of history. At source 13,312 plus 1,313 the ramp
has phase zero. The first incoming contribution is one sample later.
The 15,360 onset in the capture equals source plus one frame. I 5.7.2
does not impose that delay on this renderer. A unit input checks both
edges across a frame boundary independently of the recording. Eight
stationary lanes match the raw objects exactly in both local renders.
Non-bass differences from the captures exist on both sides of the
update, so the ramp alone cannot explain them.

### High-band energy without the additive term

To check how far I 5.7.6.4.3 alone could account for the observed
differences, remove only its addition in pseudocode 107 in an offline
diagnostic build. Keep the power estimation, gain limiting, random
sequence state, waveform masks and downstream processing. Subtract
that diagnostic from the trial to measure the contribution at output.
Subtract it from the aligned reference to estimate the energy left
unexplained by the local deterministic path. Aggregate in the high band
on the same window schedule, with the same 3 dB screen and relative
activity floor as before. The latter difference also includes any
predictor, tone, waveform, filtering and timing errors. It cannot
stand in for an isolated reference noise stem. A large mismatch here
cannot justify adjusting a noise level.

### Fractional output clocks

Rechecked Part II p.110, clause 5.11 table 47. Independently list the
five output widths at each rate and test sequence modulo five, including
a separate running phase when the counter is zero. For MP4 compare
the cumulative number of output sample times against the integer sum
of sample deltas times 48,000 divided by the track timescale. Keep
the fractional remainder in fifths. A floor at each endpoint leaves
less than one whole sample unrepresented. The extracted transport
payloads have no movie sample table. Their measurements refer to
the selected intact units only.

### Programme checks without reference PCM

Match by title, language, format and rate variant. For the two subfile
names lacking a like-named 25 fps version use the channel-check edition
with the corresponding format. Align complete 100 ms windows at zero
on the output clock. For each lane compute the cosine of these RMS
sequences against every lane at 25 fps. This compares activity over
time, including the low-frequency cue near the end of the voice check.
It cannot identify the words spoken. Count a window as quiet below
−80 dBFS pooled RMS, well below programme level. Include the zeros in
the cosine. Ignore an unmatched final fraction of a window in both.
Compare first differences on either side of each access-unit boundary
to interior differences. Neither this diagnostic nor the loudness
comparison is a listening test. Do not apply the six-channel loudness
weights to the unverified height layouts.

### C playback boundary

The C entry points are a local contract. They apply the same
`pcmUnit` to dry samples as the float writer. Use the edited external
clock of II 5.11 and annex E through the existing timeline. Retain
source speaker order from the mode of the decoded element or the
combined mode of a mixed presentation. A fixed channel count alone
cannot distinguish different speaker sets. Track the mode across
decoding and reject an observed change in the C wrapper. Use the same
speaker array as the scene for an object render.

### Prediction sign check

Rechecked I 5.7.6.4.1.3 on rendered pp.218–219. The printed sign
in pseudocode 87 differs from one obtained by minimizing residual
energy. Write the current column as y and the two delayed columns as
x and z. For residual y + a x + b z, fixing b and minimizing over a
gives the orthogonality condition

    a = (−sum(y conj(x)) − b sum(z conj(x))) / sum(abs(x)^2).

The numerator in the printed first tap has a plus before the second
term. The denominator of the second tap is also explicitly regularized.

## Complex prediction

I V1.2.1, V1.3.1 and V1.4.1,
5.7.6.4.1.3, all print a plus. See V1.4.1 pp.218–220, pseudocodes
86–89. Work on one subband at the even QMF instants of 86. Write y, x, z
for current, two slots earlier and four slots earlier. Define
Cij = sum(Xi conj(Xj)), X = (y,x,z). With e = y + a x + b z,
vary either the real or imaginary part of a. The first variation of
sum |e|² is 2 Re(conj(da) sum(e conj(x))). Both variations must
vanish. Repeating for b gives

    C01 + a C11 + b conj(C12) = 0
    C02 + a C12 + b C22       = 0
    D = C11 C22 − |C12|²
    b = (C01 C12 − C02 C11) / D
    a = (−C01 − b conj(C12)) / C11

The Gram matrix is positive semidefinite. The excess energy at any
other taps equals the squared norm of the change in prediction, so this
is a global minimum, unique for D positive. For collinear columns one
can project on either nonzero column, setting the other tap to zero.
For both zero every tap pair ties. The implementation retains the
specified zero guards, D increased by |C12|²/(2^20+1), and magnitude
cutoff 4. The resulting b need not be the unregularized minimizer,
but the minus sign still minimizes energy for that fixed b before the
cutoff. The plus leaves 2 b conj(C12) in the first equation. The two
additions in 89 fix the residual convention. Suspected misprint in 87.

The direct test minimizes the measured sum of squares by one-dimensional
parabola fits on four real axes. It uses neither the covariance routine
nor a PCM capture for its target. The printed sign failed this test
before the change. Define VAC4_TEST_PRINTED_ALPHA0 for both translation
units to reproduce the printed reading as a control. A transcription test alone would miss this discrepancy.

### A-SPX controls chosen before comparison

- I 5.7.6.4.1.1–4.1.4, all three editions, explicitly apply the reciprocal
  of the pre-flattening gain. But 85 derives G = 10^((mean−slope)/20).
  A source at the fitted slope has output dB slope + 20 log10 G = mean
  if multiplied by G. Dividing doubles deviations. Test multiplication
  on an analytic polynomial as a competing reading of table 121.
- I 5.7.6.4.2.2 and 4.5. With noise ratio r, 94 supplies power Sr/(1+r).
  On an attack 95 already assigns S to the patch in the high-energy
  limit. At a sine centre patch plus sine likewise totals S. In 99
  the denominator omits added noise at both positions. Test that same
  exclusion in assembly against the unconditional addition in 107,
  advancing the index in either case. V1.2.1 p.211 used the current
  end marker for the gain and a previous pointer in the boost.
  V1.3.1 and V1.4.1 use p_sine_at_end, derived from the previous
  interval in 92. A right-edge transient belongs to the next interval.

### Residual localization protocol

Use aligned unity comparisons and Hann windows of 2,048 output samples
spaced 480 apart. Sum positive-frequency bins by physical 400 Hz bands
(25 fps internal clock 51.2 kHz divided by 128). Name the earliest
40 ms output frame and lowest band with a window-band error power
above −60 dB relative to that channel's strongest whole window. Also
record the largest error and the first above −30 dB. These are
observable output locations. Synthesis, overlap and resampling spread
energy across neighbouring windows. Label the control frame separately.

Compare a second decode with the noise generator silenced after gain
calculation, keeping all index advances and downstream processing. A
bin has measurable generated content when the difference power exceeds
10⁻⁶ of the maximum generated bin in the same channel. Report how much
error overlaps these bins and separately how much is in bins dominated
by generated signal (dry power ≤1% of generated power). Pool dominated
bins over the excerpt, retaining the earlier 3 dB screen, ≥100 ms and
≥64 independent observations as interpretation limits. A small dry
component can still bias this test. Overlap alone cannot establish cause.

### High band decisions and remaining ambiguities

The following readings supersede older experiments. I refers to
TS 103 190-1 V1.4.1 unless otherwise indicated, II to TS 103 190-2
V1.3.1. No gain, delay or noise seed was fitted to the recordings.

| Question | Evidence and decision |
| --- | --- |
| What to flatten | I 5.7.6.4.1.1–4.1.4, pp.217–220. All three editions give the same conflicting inverse. Apply 85 directly as derived above. Suspected extra inversion in 89 or reversed exponent in 85. |
| Complex covariance and decimation | 86 strides by two and lags by two and four. Include history and HF generation delay. In 87 restore the omitted subband index on C12 by dimensional consistency. Use the sign derived above. |
| Chirp table orientation | In 88 the array expression indexes current first, while table 195 labels rows previous. Choose by row and column labels. A transition from heavy to none must decay toward zero. The reciprocal ordering would drive it toward heavy. Use 3/4 on falling values and 29/32 otherwise, then the 1/64 floor. |
| Patch and limiter borders | I 5.7.6.3.1.4–5, 71–72. Last patch shorter than three can drop, without dropping the independent envelope range. Read the stray semicolon following the patch insertion loop as punctuation. Duplicates collapse, fixed patch edges survive 0.245-octave pruning. |
| Envelope length and interpolation | 85 counts actual slots. In 90 use real power and divide by the number of complex samples, including both slots for stride two. Interpolation on estimates individual QMF bands. Off averages over each transmitted group. |
| Frame classes and noise border | I 4.3.10.4.7 and 5.7.6.3.3.1, 76 and tables 193–194. Separate fixed and relative borders. A variable right border at offset zero is contiguous with a fixed left. Left border on dependent frames comes from prior stop. The middle noise border is a signal border, including VARFIX's special rule. |
| Differential history | I 5.7.6.3.4, 80–81. Map by the first subband of each new group. Previous noise values are distinct from previous signal values. Single FIXFIX takes fine quantization. Leave the impossible negative exponential in 82 inactive. A substitution based on a negative *index* would require different text. |
| Noise floor and stereo | I 5.7.6.3.5, 83–84. Exponent 6 minus index, independent of signal precision. Apply twice the balance delta, then complementary power fractions summing to twice the sum-channel power. Equal balance gives each channel that power. The paired time grid does not share C. |
| Sine area and noise | 92–95 mark the middle bin, then mark its enclosing signal group for patch gain. Gate noise only at actual tone bins and in attack envelopes including carry, as budgeted in 99. A zero contribution still consumes one table entry. Suspected missing condition in assembly. |
| Limiting | I 4.3.10.1.7 table 122 enables 96–101 together. Cap the patch and scale its associated noise by the same ratio before boosting all components. 99 and 100 supply the energy denominator and boost ceiling. The zero-gain case requires no division. |
| Noise and phase origin | 102–108 mix A-SPX and QMF slots. Convert both ends to QMF slots and count actual generated samples across variable borders. Seed noise at zero on master reset, preincrement per band, start sine at index one and advance once per slot, conjugating odd physical bands. 5.7.6.5.2 starts time replacement at slot zero, with priority over sine, then frequency addition. |
| Companding interval and units | I 5.7.5.2 and the level derivation above. Average levels before exponentiation for independent channels, gains after exponentiation for synchronized channels. Use the union for detection and each interval for application. Keep the detector in full-scale units. |
| A-CPL | I 5.7.7.3–4, 109–113, 119. First smooth weight is 1/N, steep changes at the specified slot. Interpolate endpoint products by linearity. Use the filter output before ducking as feedback. Per-subsample band energy in 113 supports per-slot updating despite previous-frame wording in 112. No isolated real oracle for the ducker. |
| Centre and stereo prediction | I table 114 resolves duplicate branches in 59, with identity for unused prediction. I tables 33, 182, 202, 212–213 and II 5.2–5.5, 6.2.4.1 distinguish coded order, matrix order and final feeds. Follow II table 19 over its exchanged D/E example. In II table 20 use the signed predictor only with enabled SAP. Retain the table 23 centre gain after A-SPX. No support for copying a paired channel's control into the mono centre. Additional SAP and wide front decorrelator ordering remain less well tested. |

[The four-way test](../evidence/choices.txt) uses the same 13 distinct
pairings throughout. The analytic slope and tone tests failed separately
before their changes. All twelve extended unity and fitted comparisons
improved along either path. SIMPLE remained unchanged. The two changes
are supported by independent power calculations, not by the sizes of
the observed differences.

### Variable left edge and prediction history

I 5.7.5.2 extends companding to the signal envelope end, including
overhang. I 5.7.6.3.2, 75, reads Q_prev from the preceding A-SPX input.
In 86 the covariance starts at QMF slot zero even if the left border
is later. Thus those already processed slots should participate with
the prior gain, once. The stored output overhang already contains this
low band. Test restoration after detection so a synchronized detector
never sees the gain applied twice.

### Output isolation results

On the 25 fps selections, one delayed control packet and 1,920
external samples per frame imply that the synthesis in output frame
f uses packet f−1. The FFT can also see its neighbours. The [trace](../evidence/locations.txt)
keeps the preceding, nominal and following packets. The interval
crossing output frame 234 in both Silent centres has a FIXVAR to
VARFIX transition. The later large errors also occur on fixed grids.
In particular Silent 128 control 549 has two fixed envelopes, active
limiting and interpolation, no waveform override and no chirp in the
first noise group. Its centre is mono. The high-band gain mistake
therefore does not depend on surround coupling or a centre sharing
flag. A single synthetic envelope with a nonconstant cubic slope
exposes the inversion. A single tone suffices for the noise error.
The separate stereo burst at output frame 492 follows control 490's
six-slot overhang into 491. Two synthetic frames reproduce this third
defect. The first corrected stereo window peak is below −97 dB.

For the two Silent centres the new largest residual is in band 52
(20.8–21.2 kHz). At 21 kHz the 187.5 Hz grouped complex cosine exceeds
0.99999 and trial level is higher by 0.15–0.20 dB. On both height
programmes the largest grouped error is near 22.125 kHz with a
1.97 dB level difference and cosine above 0.9998. This coherent
frequency response difference is consistent with different transition
bands. I 6.2.15 specifies the ratio and recommends high-quality
anti-aliasing, without defining a filter. Keep the independently
chosen converter. A master or isolated transfer test is needed to
identify which filter contributes the difference.

[Noise measurements](../evidence/noise.txt) count measured energy
after the entire chain. The original syntax traces report no nonzero
ASF fill in these extended trials. The diagnostic silences ASF fill
and the A-SPX additive term, not tones or decorrelation. Narrow-band
power can differ even when the random sequence is identical. On
generated-dominated bins, pooled differences are within 0.30 dB for
all twelve. Only 0.018–11.15% of total error is in such bins. No file
earns a claim that only random substitution differs. SIMPLE has no
measurable generated contribution. Earlier probes comparing different
deterministic paths are used only for total-error localization.

## TS 103 448 V1.1.1 · speaker renderer

Use clauses 5.1–5.5 for the two applicable layouts in A.1, indices 1
and 3. Convert speaker identities into the local order before applying
gains. The 16-lane 9.1.6 room is absent from A.1 and retains its local
panner. The common ramp mixer applies to all three outputs.

- In 5.1.2 expose target screen origin and scale in Scene. Defaults
  represent the whole front wall. Master screen ratio is ignored
  under 5.1.5. Use 5.1.3 tables 4 and 5 for exclusions. No additional
  exclusion is specified there for mask 6. Snap searches geometric
  22.2 locations with 1/16, 4, 32 squared-distance weights. Break
  ties in 5.1.4 order. A.9 has no (0.5,0,1) target, so do not invent it.
- Implement 5.2.2 as constant-power adjacent pairs, choosing a plane
  for Z, a row within that plane for Y, then X within the row. Panning
  saturates at an edge when no neighbour exists. A.3 puts surrounds
  halfway back. A.5 puts ceiling pairs at quarter and three-quarter
  positions. Size uses the permitted minimum 20 by 20 by 8 virtual
  grid, including both endpoints. The two different spellings of the
  fade product in 12 denote one value. Divergence in 15 overrides size.
  Anchored routing follows table 6, with m = sqrt(1/2) checked on p.29.
- Apply 5.3 table 7 configurations 1 and 8, with position-dependent
  default and custom dB gains. Use the same calculation for the final
  block in 17, since 18 needs one gain per update. Anchors receive no
  trim. Presentation balance remains separate from object gains.
- II V1.3.1 5.9.2 and F.1 tie metadata to the returned codec frame.
  I 5.6.1–2 table 188 aligns control in whole frames. Use the aligned
  control clock for the frame origin, an interpretation of the
  decoder/renderer interface. The 1,313 sample IMDCT-to-output impulse
  lag omits the spectral front end's time origin. Keep that physical
  lag distinct. At 2,048 samples the control queue is one frame, so
  6 × 2,048 + 32 × 32 + 2,048 = 15,360. TS 103 448 pp.32–33, 5.5.2–3
  prescribes the within-frame offset and D+1 increments. Count once
  per sample across all speakers, otherwise the scalar counter inside
  the loop in 19 would move later speakers by fewer steps. Increment
  before multiplication. Retarget from actual current gains. A linear
  ramp has no subsequent energy normalization.

The reference's outgoing contribution ends one sample earlier. Keep
the explicit D+1 denominator by default. This output check cannot identify
the algorithm in the capture or the cause of the stationary errors.

## Finite, random-access sources

Part I sync and TOC syntax and II 5.1.3 determine the offset, length,
clock, independence and grouping. A raw sync wrapper with an extended
size retains its actual prefix length for the later CRC calculation,
even when the value would fit the short form. Read only the clock
prefix of subsequent packets when building the callback index. Decode
the presentation from the first TOC. A demuxer may provide the raw
payload ranges itself. The source must be stable. Clock, size, CRC
and synthesis errors are checked at their point of use.

An independent frame permits fresh syntax, but the overlap, filter
and recursive gain states preceding it can still affect exact PCM.
During sequential reader playback, keep a complete snapshot before
an independent frame. During a jump, save the requested unit instead.
For an earlier position use the closest available exact state
or restart at an independent counter-zero source splice (I 6.2.19)
or the first packet. This can take linear time. Neither guessed
preroll nor a zeroed ordinary random-access frame is sample-exact in
general. Prepared copies use no callback, allocation or waiting.
The fixed window bounds resident output. Temporary work is bounded
by packet and presentation limits and the index scales with packet
count. No hard realtime claim for worker decode or seek.

### Approximate entry on a worker

The access point is an independent unit at or before the requested
settling interval. Stop at a hard splice. Discard temporary states at
the next exact traversal and keep them out of the snapshot index.
The calculation below is a local estimate, outside the exact algorithm.

For a stable A-SPX grid, write successive envelope lengths in QMF slots
as N + a(i+1) − a(i). Adjacent borders cancel. Starting with a zero left
border, m skipped units account for mN + a(m) slots. The generator in
I 5.7.6.4 advances by one phase step and one noise draw per active
subband per slot. For a width w and elapsed slots e, seed the noise
position with ew modulo 512 and the phase with (1 + e) modulo 4. A
change of master grid can reset the noise sequence inside the skipped
interval. The entry point cannot recover that reset or the actual state
of the filters. Report the traversal as approximate even when a tested
interval happens to agree sample for sample.

### A-JOC matrix timing, independent of speaker ramps

Reopened the earlier choice in II 5.7.3.4 after isolating a one-slot
startup difference upstream of the speakers. V1.1.1 table 49 p.74,
V1.2.1 table 48 p.83 and V1.3.1 pseudocode 17 p.88 all advance the
previous interpolation before accepting a new point. The signalled
start is the first included slot in 6.3.6.4.2. It can be the left
endpoint. In fact a ramp of length D between times s and s+D has
D increments and includes both endpoints. At s the value is the
previous trajectory evaluated at s. At s+1 the new slope contributes
once. This gives the printed order without the spurious extra step
if the increment counter starts at one. Retargeting at the shared
endpoint leaves the old ramp complete. This interpretation also works
across a packet boundary. Test it for both dry matrix applications
and the wet path before comparing captures. It is distinct from the
per-sample TS 103 448 speaker update.

The independent interrupted-ramp test failed with the earlier order
and passed with the printed order, including the reduced path. In
both supplied captures every non-bass stationary lane improved and
the LFE was unchanged. The channel-only reference set has no A-JOC
reconstruction. The first non-bass time is now 2,113 on both sides.

For the moving signal test gain laws against the isolated object at
the same clock. On samples 15,360 through 16,383 let t run in 1,024
steps from 1/1,024 to 1. Gains sqrt(1−t), sqrt(t) agree with the
captures to −121.4 dB at unity. Their combined energy agrees with
the unpanned signal within 0.000005 dB. This is consistent with
interpolating power. It explains the one-sample end difference and
the larger error during the transition. It cannot establish the
implementation used for capture. TS 103 448 V1.1.1 pseudocode 19
instead applies the interpolated gain directly to the input. Keep
the published rule as the default. Linear power is an explicit option.

The local linear-power option uses D steps, with at least one step for a
zero-duration update. For like signs, keep the common sign and take the
square root of the interpolated squared magnitude. A zero endpoint takes
the sign of the other endpoint. Across a sign change, interpolate the
signed gains directly so the trajectory passes through zero. This extension
is a design choice. The measured transition has nonnegative endpoints.

## Fractional boundary controls

Use the Part II table 47 cadence. For 29.97 fps the converter consumes
1,536 samples and produces 8,008/5 on average. The phase determines
the remainder modulo 960 of 1,536 × 1,001 × phase. For a call spanning
two frames choose phase p so that 2p equals the original phase modulo
five. Hence p equals three times the original phase modulo five.
At 25 fps conversion of 2,048 to 1,920 samples has no remainder. Merge
pairs before conversion, preserving the complete native signal and
filter history. Require identical output including samples straddling
the former boundaries. Using the unmodified phase deliberately fails
this check on the fractional case.

Calculate first differences separately in every lane, weighting their
energies equally, excluding the first sample. Also check offset classes,
the previous and next eight samples, the native clock and a matched
section from the other encoding. Estimate the comparison lag once by
summing the cross-correlations for 17 evenly spaced sections, restricted
to ±4,800 samples. The matched control is another lossy encoding. Do
not infer a source discontinuity from a residual. Use centered short
windows of 17, 65 and 257 first differences to distinguish an isolated
peak from sustained excess. In a separate control disable generated
noise alone, as in the high-band comparison. For full step x and
muted step y, separate the edge minus interior mean-square difference
into contributions from y², (x−y)² and 2y(x−y), each divided by
interior mean x². Retain the cross term even when it is negative.

### Why the first difference can peak on a slot grid

A frame contains exactly 24 or 32 QMF slots at the two rates. I
5.7.6.3.1.4 pseudocode 71 sets a patch displacement d equal to the
new end minus the master start plus a parity term. Thus d is even.
In 89 the copied low-band term is coherent with its source. By
5.7.4.2 pseudocode 66 the ratio of synthesis modulation factors
for subbands k+d and k is exp(i π d (2n−255)/128). The phase term
is unchanged by n → n+64 when d is even. At indices 63 and 0,
immediately either side of the slot boundary, the ratios are
exp(−i π d/128) and exp(+i π d/128). In the interior their relative
phase rotates. Coherent high and low bands therefore need not
produce equal step energy at every position. A packet boundary
always samples the same filter-bank phase before rate conversion.
The 128-input-sample converter delay is exactly two such slots.

Check this prediction with a second diagnostic muting only the
gain-scaled patch after estimating and limiting the gains. Keep
the noise, sine, replacement masks and downstream processing.
Measure first-difference energy on packet edges, on the other slot
edges floored to the same external clock, and at every phase within
the 64-input-sample cycle. Use the same energy partition as above.
An elevated cross term on interior slots would locate a periodic
effect independently of packet resets. The diagnostic is not a
candidate decoder change.

The [independent slot check](../evidence/slots.txt) recovers the
complex synthesis kernel with two basis impulses. The predicted
rotation agrees within 5 × 10⁻¹⁶. With no cross term the phase-zero
ratio is unity within 2 × 10⁻⁷. Identical copies at even displacements
8 through 32 raise it to 1.168–1.328. Reversing the copies lowers it
below 0.80. There is no packet or sample-rate converter in this test.

### Rate-conversion passband

I 6.2.15 in V1.2.1, V1.3.1 and V1.4.1 gives the same high-quality
anti-aliasing recommendation. None gives a design, a transition width
or coefficients. The [complex tone check](../evidence/passband.txt)
measures the existing 25 fps converter alone. Its gain error is under
0.0003 dB at the probes from 1 through 22.3125 kHz. Attenuation exceeds
118 dB at 24 and 25 kHz. The change of response near Nyquist in the
captures could be consistent with another transition band. This does
not prove where that response arose. Moving our cutoff to imitate it
would have no independent support.

### Whole-programme phase check

The [fourteen measurements](../evidence/patches.txt) refer to seven
distinct variants at each rate, counting identical wrappers once.
Use the floor of absolute slot time at the external clock. In all
seven fractional variants the cross term was positive on the packet
grid and also on interior slot boundaries. On the latter the RMS
ratio was 1.070–1.123, falling to 0.992–1.028 after removing only
the copied patch. For 25 fps the corresponding ratios were
1.017–1.111 and 0.970–1.001. Removing generated noise alone did not
eliminate the fractional peaks. The observed concentration follows
the subband cycle within a frame. It does not require a rate-converter
restart or justify filtering samples selectively at packet boundaries.
These tests cannot identify the pre-encode waveform.

### Independent upper-band measurement

To exclude the interpolator used in the earlier lag search, take
N = 8,192 and compare unfiltered samples on their own grids. Use a
periodic Hann at n for the reference and n−1/2 for the trial beginning
97 samples later. The trial DFT uses exp(−2πikn/N). Its physical
sample time relative to the reference is n−1/2, so multiply the
result by exp(πik/N). At zero delay both adjustments vanish. An
analytic 21 kHz cosine gave relative error 1.269 without that rotation
and 7 × 10⁻¹⁵ with it. A deliberate 1% amplitude step measured 1%.

At a fixed frequency, stack all windows and channels into two complex
vectors x and y. The exact identity

    ‖x−y‖² = (‖x‖−‖y‖)² + 2(‖x‖ ‖y‖ − Re ⟨x,y⟩)

separates a discrepancy in norms from a nonnegative term measuring
loss of alignment. The first term is unavoidable at the measured
levels, even for perfectly proportional vectors. No change of level
is applied. In the [eight surround pairs](../evidence/response.txt),
that term alone accounts for over 99.97% of error power above 20 kHz.
At the exact 21 kHz bin the ratios span 0.1286 to 0.1292 dB. At
22.125 kHz they span 1.7236 to 1.7277 dB. Earlier results for
187.5 Hz groups also reflect the distribution of programme energy
within each group. This narrower check separates the common response
from different spectral weighting. It supports a shared transition
band difference and excludes random phase as the dominant cause.
The measurements cannot locate the filter in either chain.

### Discarded output and exact replay

I V1.4.1 §§5.5–5.7 (pp. 185–197), 6.2.15 (p. 268), 6.2.19
(p. 272) and II V1.3.1 §§5.11 (p. 110), E.3 (p. 222).
The decoder still runs the overlap, banks, metadata, gain and object
processing in order. Even a long run of independent units can carry
history. A controlled splice clears it. Use that boundary for strict
in-memory sources too. Keep recovery sequential because its fade uses
previous PCM. The counter-zero phase belongs to the stream index.

For an output that nobody reads, the converter needs only the last
256 input times and the next header phase. A dot product never feeds
another dot product. Skip those products during replay unless saving
the unit, recovering, or applying a subsequent speaker mix. Check
both input spans against a conservative float bound. Each normalized
tap has magnitude at most two (checked at construction). Inputs below
one float maximum divided by four times the width leave a factor of
two for rounding. Otherwise run the ordinary calculation and error
checks. Keep the three immutable coefficient banks across traversals,
with separate history in each decoder. No coefficients come from
the comparison. A joined input still uses the full calculation.

Snapshot placement is local policy. During a jump save the requested
unit with real PCM in the ordinary checkpoint. Suppress intermediate
replacements through that refill. Retain the optional evenly spaced
states, including any reached during replay. An approximate traversal
can neither create nor restore those states. A pair of preceding
indices per 256 units bounds the backward search for a splice or a
sync point. The actual settling rule and the noise estimate above
are unchanged. The page directory takes at most 43,752 bytes at the
reader limit with 32-bit indices. It does not bound recursive replay.

The preview-return test failed on a reader with further reads disabled.
The fractional in-memory splice test replayed the old source before
this change. Both compare the requested bytes with continuous playback.
The sparse preview test spans a page boundary, a splice and a settling
request larger than the source.

### Video timestamps and the converter

Checked rendered pages of [I V1.4.1](https://www.etsi.org/deliver/etsi_ts/103100_103199/10319001/01.04.01_60/ts_10319001v010401p.pdf)
(pp. 74, 191–192, 268, 272) and
[II V1.3.1](https://www.etsi.org/deliver/etsi_ts/103100_103199/10319002/01.03.01_60/ts_10319002v010301p.pdf)
(pp. 53, 110, 222, 251). I §4.3.3.2.6 fixes the ratios and §6.2.15
recommends high-quality anti-alias filtering. II §§4.8.8 and 5.11
require the rate and the counter-dependent output schedule. Neither
edition specifies a converter group delay, phase filter, passband
edge, ripple tolerance or stopband floor.

I §6.2.18 leaves timestamp signaling to the application and recommends
a reference at N/2 in the composition buffer. I §5.5.3 passes the
earliest N samples from that buffer to alignment. For a single
base-rate frame on the ordinary dry path, start an impulse at N/2.
Add the signal delay from §5.6.2 table 188, the six 64-sample slots of
§5.7.1, the [577-sample bank peak](#analysis-alignment-and-synthesis)
and the converter's 128 internal samples (zero on bypass). The control
delay in frames holds metadata for the corresponding audio. Adding it
to the waveform again would count part of the delay twice.

Let P/Q be output samples per input sample. For frame phase s, let
R = (s N P) mod Q. The converter evaluates output i at internal time
(i Q − R) / P − 128. Thus a point at internal time t before conversion
appears at (P(t + 128) + R) / Q relative to that frame's integer
output start. The sign of R follows from flooring the start. Over a
continuous run, adding each integer start to its remainder restores
the exact rational clock. II table 47 repeats after five frames, and
II E.2 table E.1 gives the same elapsed time in media ticks. A
counter-zero splice inherits the running phase and clears signal
memory. This implementation discards the old tail at that boundary.
There is no independent test of seamless switching with overlapping
old and new signals.

[An impulse test](../spectral-tests/resample.cpp) uses the printed
alignment rows independently of the bank and tests all 14 indices
and five starting phases. This measures a timestamp offset within
untrimmed PCM. It establishes neither the encoder's lookahead nor a
container's choice of origin. II H.1.4 allows compensation in an edit
list or upstream. Keep the existing media interval and document the
[host scheduling rule](integration.md#video-timestamps). No shift or
response inferred from the recorded pairs enters decoding.

### Measuring the phase filters

[clock.cpp](../tools/clock.cpp) uses one unit impulse per 256 input
samples in each of 256 residue classes, split into two sets of 128
channels. The effective support spans ages 0–255 from floor(i Q/P).
Reading P consecutive settled output times visits every fractional
phase once because P and Q are coprime. The resulting impulse weights
include float output rounding. The probe never reads the private taps.

For input frequency ω in radians per sample and fractional position f,
let H = Σ h[a] exp(−iωa) and M = Σ a h[a] exp(−iωa). The remaining
phase after removing the nominal delay is arg(H exp(iω(128 − f))).
Differentiating the phase gives group delay f + Re(M/H) in input
samples. Use the complex mean across phases for the coherent response.
Parseval gives the total power in all other lines as the mean squared
distance from that mean. This includes interpolation images on the
upward conversions. For downward conversion also measure the largest
gain of an input at or beyond the output Nyquist frequency.

Use a passband ending at 92% of the smaller Nyquist frequency, the
reflection of 100% about the local 96% cutoff. This leaves the same
guard on each side of the cutoff. The thresholds in the probe are
regression limits for this design. See the [grid results](measurements.md#converter-response-and-delay).

### Index interruption and rendered cuts

An interrupted offline index build could leave the work cursor on a
discarded unit. An exact request inside that unit then returned silence
without a new read. The regression interrupts the fourth packet read,
restores I/O and requests 512 samples in the third packet. Retire the
work cursor on any exception. Only completed snapshots retain a valid
preceding unit. This is local error handling and leaves the public C
seek path unchanged.

The object replay test moves the native fixture’s direct and coded
groups to rate index 2. I table 83 gives 2,048 internal samples
in both cases. Include the single frame-rate factor flag for index 2
(I §4.2.3.4 table 7, p. 30 and II §6.2.1.3, p. 115). Check the
converted speaker output during a cold jump, at a learned boundary
without I/O after a preview, and on the following unit. A snapshot
must retain the converted PCM and the input history of the filter.

### Cold seek comparison

Use a fresh public reader per position with no optional points.
Measure the worker call through the ready copy. Comparing only
`vac4_seek` would miss the exact replay. A separate sequential pass
checks each exact interval. The comparison requires identical float
bytes between builds in both modes, including signed zeros, and
unchanged callback counts and settling lengths. The synthetic 5.1
writer reuses the channel fixture and the index 2 flag above. Clear
both the global and audio independence flags between sync points.
Use the nonzero counter wrap on the continuous tests, and independent
counter zero at each deliberate reset in the three-hour test. This
separates the cost of long histories from the cost of a large index.
See the [measurement procedure](measurements.md#cold-seeks-on-generated-streams).
