# Audio analysis prototype

Analysis is separate from unchanged audio delivery. A disconnected video pin performs no analysis or GPU work. While a video session is active, audio capture takes a short route snapshot and attempts bounded copies into a preallocated queue. It never waits for FFT, resampling, feature history, video delivery, or a full capture queue. Busy/full queues discard analysis work and report drops; they do not alter the audio delivery result.

## Formats and bounded work

The decoder accepts unsigned 8-bit and signed 16/24/32-bit PCM, IEEE float 32/64, and corresponding WAVEFORMATEXTENSIBLE representations. It validates format lengths, container/valid bits, block alignment, average byte rate, channel mask, and subtype. Current analysis limits are 1–8 channels and 8–384 kHz. Other valid playback formats remain opaque and use synthetic visuals; these analysis limits are not transport restrictions.

Speaker masks determine channel order and downmix weights. Front channels, center, surrounds, and back center have explicit weights; each output side is normalized for headroom and LFE is retained separately. Legacy mono/stereo receive conventional masks; ambiguous legacy multichannel layouts fall back. Non-finite float values become zero and float values are clamped only in the analysis copy. Playback bytes are untouched.

There are 16 capture slots, each at most 15 ms and 16 KiB, bounding queued input by 240 ms and 256 KiB. One Receive copies at most 64 KiB and no more than the fixed queue capacity. Large packets or high-rate layouts may therefore lose analysis work and fall back rather than increasing playback latency. Partial interleaved frames carry between queued blocks; gaps and format/generation changes reset the relevant DSP state.

The analysis-only FIR resampler produces 48 kHz features using 128 fractional phases and 64–512 Blackman-windowed sinc taps according to the downsampling ratio. The independently implemented radix-2 FFT uses a 2048-sample periodic Hann window and a 512-sample hop. Features include stereo waveforms, RMS/peak, 32 logarithmic bands, smoothed bass/mid/treble, spectral-flux onset, stereo spread, and LFE energy. Stereo spectral powers are combined so opposite-phase channels do not cancel their band energy.

## Timing and fallback

Capture scales byte offsets within each sample's presentation interval; it does not apply the playback rate a second time. Feature history contains 512 bounded records. Selection uses a record only when its analyzed endpoint is no later than the frame's presentation time and its generation matches the frame. Audio Receive retains its entry generation, so a flush/segment arriving during a call cannot relabel that call's old data as new. This prevents old features from leaking through before an asynchronous worker reset.

A timestamped synthetic source drives the same feature structure. Unsupported formats, untimed input, starvation, and overload have distinct modes. Normal transitions blend over roughly 400 ms, with further per-frame smoothing. Real digital silence remains real silence, with ambient motion supplied by the composition. Pause does not advance rendering beyond bounded preroll; EOS does not create an endless synthetic tail.

Start-only PCM timestamps derive an analysis endpoint from payload duration when arithmetic is safe. Unrepresentable derived endpoints use untimed fallback; original sample timestamps and flags still reach audio unchanged. Out-of-range analysis timing is rejected without a playback error. These safeguards do not establish measured audible-to-visible synchronization, which remains a qualification task.

## Status and tests

Capabilities include `ZP_CAP_AUDIO_ANALYSIS` and `ZP_CAP_CPU_FALLBACK`. Status fields `analysisMode` (offset 120) and `analysisDrops` (124) retain the 128-byte ABI v1 record size. Modes are 0 inactive, 1 real, 2 unsupported, 3 untimed, 4 starved, 5 overloaded. The mode describes features selected for rendering. `analysisDrops` saturates at UINT32_MAX and counts the active analyzer session; video-session reset clears it.

`analysis_units` checks format conversion, valid-bit packing, non-finite values, downmix headroom, FFT versus direct DFT, resampling amplitude/count/alias suppression, partial frames, causal and generation-separated history, digital silence, bounded capture, overflow, and smooth synthetic fallback. `analysis_graph` checks exact audio and causal features through 48→96 kHz, unsupported/untimed input, and extreme start-only timestamps through a headless CPU path. Its private probe is absent from the production DLL.
