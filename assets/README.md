# Audio assets

Put these files here:

- `music.wav`
- `dispatch.wav`

Current loader requirements:

- RIFF/WAVE
- 16-bit PCM
- mono or stereo

The application expects:

```text
assets/music.wav
assets/dispatch.wav
```

The dispatch WAV is converted to mono and processed at runtime for the DualSense speaker.
