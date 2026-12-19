# Community presets

Presets shared by Virtual Steering users. The phone app (Presets > Community) reads `presets/catalogue.json` from this repository,
shows what each preset does, and installs it as a normal local preset **only when you tap Install**. Nothing is applied automatically.

There are **no community presets yet**: the catalogue below starts empty on purpose. Ratings and download counts do not exist and are not made up.

## Add a preset

1. In the app, set up the controls the way you want, then Presets > Edit (or Save current setup) and **Export (copy)**. The JSON you get is the
   preset format. Keep only the preset you want to share.
2. Save it as `presets/community/<your-id>.json` (letters, digits, `-` and `_` only).
3. Add an entry to `presets/catalogue.json`:

```json
{
  "id": "gta5-driving",
  "name": "GTA 5 driving",
  "game": "Grand Theft Auto V",
  "mode": "car",
  "description": "What it is for, and any in-game setting it needs.",
  "creator": "your name",
  "version": 1,
  "minAppVersion": "1.3.7",
  "url": "https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/main/presets/community/gta5-driving.json",
  "verified": false
}
```

`mode` is `car`, `plane` or `shooter`. `version` is a whole number: raise it when you change the preset, so installed copies show "update available".
`verified` is only for the maintainer to set after testing the preset.

## What the app checks

Downloaded presets are untrusted text and are only ever read as data. The app refuses a preset when:

- the download address is not `https://raw.githubusercontent.com/oohhhyyaa1/virtual-steering/...json` (no other host, no redirects, no query),
- the file is larger than 32 KB or the catalogue larger than 256 KB, or it is not valid JSON, or its `schemaVersion` is not 1,
- any number is outside the app's own limits (for example `deadzone` 0 to 0.2, `tiltRange` 15 to 180), or a value has the wrong type,
- a button `id` does not exist for the preset's mode, appears twice, has a label over 24 characters, or a `bit` that is not a single controller button,
- the name or notes contain control characters or are too long, or there are more than 40 buttons.

Unknown fields are dropped (and reported in the preview). A preset can never mark itself as a built-in preset.
After installing, a community preset is an ordinary local preset: edit it, delete it, or remove it again from Presets > Community.
