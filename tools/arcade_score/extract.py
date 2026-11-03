#!/usr/bin/env python3
"""Generate src/audio_arcade_scores.h from the arcade sound program.

usage: extract.py HARNESS SOUND_ROM OUT.h
HARNESS is sound_harness.c built with -O2; SOUND_ROM is 136033.421 + 136033.422
concatenated. Each race's song command comes from the game's table at 0x1ef7a.
The header holds notes and FM patches only, so the game needs no ROM to run.
"""
import os
import subprocess
import sys

SONGS = [("PRACTICE", 8), ("BEGINNER", 10), ("INTERMEDIATE", 12),
         ("AERIAL", 14), ("SILLY", 20), ("ULTIMATE", 24)]
PITCH_ONLY = 0xFFFF
LEVEL_ONLY = 0xFFFE  # A TL change inside a held note: midi holds the operator, bend the TL.
SEMITONE = [0, 1, 2, 2, 3, 4, 5, 5, 6, 7, 8, 8, 9, 10, 11, 11]
SECONDS = 240
ENDINGS = [9, 11, 13, 18, 23, 25]  # Game table at 0x1EF92, by race.
ENDING_AT = 6.0
FINISH_TO_ENDING = 100.0 / 60.0
# Collision cues, by sound command. Triggers and evidence are in src/audio.c.
SFX = [("wall", 0x34), ("bar", 0x42), ("steelie", 0x32), ("fall", 0x45),
       ("crash", 0x3D), ("shatter", 0x38), ("reform", 0x3C)]
# These two write only POKEY registers.
POKEY_SFX = [("land", 0x5D), ("shards", 0x5F)]
POKEY_TICK = 0.0073  # From the command to the driver's first POKEY tick.
ENDING_MAX = 8.0  # Aerial and Silly run on; the arcade moves to its tally.
MAX_SECONDS = 150


def parse(text):
    r = [0] * 256
    notes = []
    active = [None] * 8
    patches = {}
    for line in text.splitlines():
        t, a, v = line.split()
        if a.startswith("P"):
            continue
        t = float(t)
        a = int(a, 16)
        v = int(v, 16)
        if a == 0x14:
            continue
        if a != 8:
            changed = r[a] != v
            r[a] = v
            # Pitch moves inside a held note carry slides and vibrato.
            if changed and t >= 1 and 0x28 <= a <= 0x37 and active[a & 7] is not None:
                ch = a & 7
                kc = r[0x28 + ch]
                notes.append({"t": t - 1, "ch": ch, "dur": 0.0, "patch": PITCH_ONLY,
                              "midi": 12 * (((kc >> 4) & 7) + 1) + 1 + SEMITONE[kc & 15],
                              "bend": r[0x30 + ch] >> 2})
            continue
        ch = v & 7
        if active[ch] is not None:
            active[ch]["dur"] = t - 1 - active[ch]["t"]
            active[ch] = None
        if v & 0x78 and t >= 1:
            kc = r[0x28 + ch]
            ops = lambda base: tuple(r[base + ch + 8 * o] for o in range(4))
            patch = (r[0x20 + ch] & 0x3F, ops(0x40), ops(0x60), ops(0x80),
                     ops(0xA0), ops(0xC0), ops(0xE0))
            note = {"t": t - 1, "ch": ch, "dur": 0.0,
                    "midi": 12 * (((kc >> 4) & 7) + 1) + 1 + SEMITONE[kc & 15],
                    "bend": r[0x30 + ch] >> 2,
                    "patch": patches.setdefault(patch, len(patches))}
            notes.append(note)
            active[ch] = note
    return notes, list(patches)


def find_loop(notes):
    """Smallest exact repeat of (channel, pitch), so a song can loop seamlessly."""
    keyed = [n for n in notes if n["patch"] != PITCH_ONLY]
    s = [(n["ch"], n["midi"]) for n in keyed]
    size = len(s)
    for start in range(0, min(size // 3, 300)):
        for period in range(32, (size - start) // 2):
            if s[start:size - period] == s[start + period:]:
                return keyed[start]["t"], keyed[start + period]["t"] - keyed[start]["t"]
    return None


class SoundTable:
    """The 6502's command tables: voices, their channels and priorities."""

    def __init__(self, path):
        with open(path, "rb") as f:
            self.rom = f.read()

    def _voices(self, command):
        rom = self.rom
        sound = rom[0x1BA5 + command]
        return range(rom[0x1C23 + sound], rom[0x1C23 + sound + 1])

    def priority(self, command):
        priorities = {self.rom[0x1CB1 + x] for x in self._voices(command)}
        if len(priorities) != 1:
            raise ValueError(f"command {command:#x} mixes priorities")
        return priorities.pop()

    def ym_mask(self, command):
        """Voice slots 0 to 3 are POKEY; slots 4 to 11 are YM channels 0 to 7."""
        mask = 0
        for x in self._voices(command):
            slot = self.rom[0x1E03 + x]
            if slot >= 4:
                mask |= 1 << (slot - 4)
        return mask


def parse_sfx(text):
    """As parse, with TL moves inside held notes and the chip state a cue relies on."""
    r = [0] * 256
    notes, patches, active = [], {}, [None] * 8
    ends = [0.0] * 8
    pms_ams = [0] * 8
    lfo = {"rate": 0, "pmd": 0, "amd": 0, "wave": 0}
    for line in text.splitlines():
        t, a, v = line.split()
        if a.startswith("P"):
            continue
        t, a, v = float(t), int(a, 16), int(v, 16)
        if a == 0x14:
            continue
        cue = t >= 1
        if a != 8:
            changed = r[a] != v
            r[a] = v
            if not cue:
                continue
            if a == 0x18:
                lfo["rate"] = v
            elif a == 0x19:
                lfo["pmd" if v & 0x80 else "amd"] = v & 0x7F
            elif a == 0x1B:
                lfo["wave"] = v & 3
            elif 0x38 <= a <= 0x3F:
                pms_ams[a & 7] = v
            elif changed and 0x28 <= a <= 0x37 and active[a & 7] is not None:
                ch = a & 7
                kc = r[0x28 + ch]
                notes.append({"t": t - 1, "ch": ch, "dur": 0.0, "patch": PITCH_ONLY,
                              "midi": 12 * (((kc >> 4) & 7) + 1) + 1 + SEMITONE[kc & 15],
                              "bend": r[0x30 + ch] >> 2})
            elif changed and 0x60 <= a <= 0x7F and active[a & 7] is not None:
                notes.append({"t": t - 1, "ch": a & 7, "dur": 0.0, "patch": LEVEL_ONLY,
                              "midi": (a - 0x60) >> 3, "bend": v})
            continue
        ch = v & 7
        if not cue:
            continue
        if active[ch] is not None:
            active[ch]["dur"] = t - 1 - active[ch]["t"]
            active[ch] = None
        if v & 0x78:
            kc = r[0x28 + ch]
            ops = lambda base: tuple(r[base + ch + 8 * o] for o in range(4))
            patch = (r[0x20 + ch] & 0x3F, ops(0x40), ops(0x60), ops(0x80),
                     ops(0xA0), ops(0xC0), ops(0xE0))
            note = {"t": t - 1, "ch": ch, "dur": 0.0,
                    "midi": 12 * (((kc >> 4) & 7) + 1) + 1 + SEMITONE[kc & 15],
                    "bend": r[0x30 + ch] >> 2,
                    "patch": patches.setdefault(patch, len(patches))}
            notes.append(note)
            active[ch] = note
        ends[ch] = t - 1
    return notes, list(patches), ends, pms_ams, lfo


def parse_pokey(text):
    """Writes to POKEY's channel 1 and 2 registers after the command. 3 and 4 stay silent."""
    events = []
    last = {}
    for line in text.splitlines():
        t, a, v = line.split()
        t = float(t)
        if not a.startswith("P") or t < 1:
            continue
        reg = int(a[1:], 16)
        if reg == 8 and int(v, 16) & 0x51:
            # 0x78 is the idle value; a cue only runs at 0x28.
            if int(v, 16) != 0x78:
                raise ValueError(f"unsupported AUDCTL {v}")
        if reg > 3:
            continue
        value = int(v, 16)
        if last.get(reg, 0) != value:
            events.append((t - 1 - POKEY_TICK, reg, value))
            last[reg] = value
    if any(last.get(reg, 0) for reg in (1, 3)):
        raise ValueError("cue does not return POKEY to silence")
    return events


def main():
    harness, rom, out = sys.argv[1:4]
    table6502 = SoundTable(rom)
    lines = ["/* Generated by tools/arcade_score/extract.py. Do not edit. */",
             "#ifndef MARBLE_AUDIO_ARCADE_SCORES_H",
             "#define MARBLE_AUDIO_ARCADE_SCORES_H", "",
             "#include <stdint.h>", "",
             "typedef struct ArcadeNote { float time, duration; uint8_t channel, midi, bend; uint16_t patch; } ArcadeNote;",
             "typedef struct ArcadePatch { uint8_t connection; uint8_t dt_mul[4], tl[4], ks_ar[4], d1r[4], dt2_d2r[4], d1l_rr[4]; } ArcadePatch;",
             "typedef struct ArcadeSong { const ArcadeNote *notes; const ArcadePatch *patches; int note_count; float length; int bass_channel; int pulse_channel; float mean_pitch[8]; } ArcadeSong;",
             "/* A collision cue. end[c] is when its voice on channel c lets go of that channel. pms_ams is register 0x38+c. */",
             "typedef struct ArcadeSfx { const ArcadeNote *notes; const ArcadePatch *patches; int note_count; float end[8]; uint8_t channels, priority, pms_ams[8], lfo_rate, lfo_pmd, lfo_amd, lfo_wave; } ArcadeSfx;",
             "typedef struct ArcadePokeyEvent { float time; uint8_t reg, value; } ArcadePokeyEvent;",
             "typedef struct ArcadePokeyCue { const ArcadePokeyEvent *events; int event_count; float length; } ArcadePokeyCue;",
             "/* What each race's song holds against collision cues on the same YM channels. */",
             "typedef struct ArcadeSongHold { uint8_t channels, priority; } ArcadeSongHold;",
             ""]
    table = []
    for name, command in SONGS:
        text = subprocess.run([harness, rom, str(command), str(SECONDS), "1"],
                              capture_output=True, text=True, check=True).stdout
        notes, patches = parse(text)
        loop = find_loop(notes)
        if loop:
            base, length = loop
            notes = [n for n in notes if base <= n["t"] < base + length]
        else:
            base = notes[0]["t"]
            notes = [n for n in notes if n["t"] - base < MAX_SECONDS]
            length = notes[-1]["t"] + max(notes[-1]["dur"], 0.5) - base
        counts = [0] * 8
        sums = [0] * 8
        for n in notes:
            if n["patch"] == PITCH_ONLY:
                continue
            counts[n["ch"]] += 1
            sums[n["ch"]] += n["midi"]
        means = [sums[c] / counts[c] if counts[c] else 0 for c in range(8)]
        used = [c for c in range(8) if counts[c]]
        bass = min(used, key=lambda c: means[c])
        pulse = max(used, key=lambda c: counts[c])
        lines.append(f"static const ArcadeNote arcade_notes_{name.lower()}[] = {{")
        for n in notes:
            lines.append(f"    {{{n['t'] - base:.4f}f, {max(n['dur'], 0.02):.4f}f, {n['ch']}, {n['midi']}, {n['bend']}, {n['patch']}}},")
        lines.append("};")
        lines.append(f"static const ArcadePatch arcade_patches_{name.lower()}[] = {{")
        for p in patches:
            arrays = ", ".join("{" + ", ".join(str(x) for x in op) + "}" for op in p[1:])
            lines.append(f"    {{{p[0]}, {arrays}}},")
        lines.append("};")
        lines.append("")
        table.append(f"    {{arcade_notes_{name.lower()}, arcade_patches_{name.lower()}, {len(notes)}, {length:.4f}f, {bass}, {pulse}, "
                     "{" + ", ".join(f"{m:.1f}f" for m in means) + "}},")
        print(f"{name}: {len(notes)} notes, {len(patches)} patches, {length:.1f}s, "
              f"{'looped' if loop else 'whole'}, bass ch{bass}, pulse ch{pulse}, used {used}")
    def cue_lines(name, notes, patches):
        lines.append(f"static const ArcadeNote arcade_notes_{name}[] = {{")
        for n in notes:
            lines.append(f"    {{{n['t']:.4f}f, {max(n['dur'], 0.02):.4f}f, {n['ch']}, {n['midi']}, {n['bend']}, {n['patch']}}},")
        lines.append("};")
        lines.append(f"static const ArcadePatch arcade_patches_{name}[] = {{")
        for p in patches:
            arrays = ", ".join("{" + ", ".join(str(x) for x in op) + "}" for op in p[1:])
            lines.append(f"    {{{p[0]}, {arrays}}},")
        lines.append("};")

    # The real dizzy sound (command 0x39, sent by ROM 0x25DAA), looped while stunned.
    text = subprocess.run([harness, rom, "57", str(SECONDS), "1"],
                          capture_output=True, text=True, check=True).stdout
    notes, patches = parse(text)
    loop = find_loop(notes)
    if loop:
        base, length = loop
        notes = [n for n in notes if base <= n["t"] < base + length]
    else:
        base = notes[0]["t"]
        notes = [n for n in notes if n["t"] - base < 24]
        length = 24.0
    for n in notes:
        n["t"] -= base
    dizzy_length = length
    cue_lines("dizzy", notes, patches)
    print(f"DIZZY: {len(notes)} notes, {len(patches)} patches, {length:.1f}s, {'looped' if loop else 'cut'}")

    # Observed in MAME on real runs. At the finish line: command 47, then about 100
    # frames later the race's ending. At time-up: command 63 with the ending together.
    def ending_notes(song, ending):
        env = dict(os.environ, CMD2=str(ending), T2=str(ENDING_AT))
        text = subprocess.run([harness, rom, str(song), "30", "1"], env=env,
                              capture_output=True, text=True, check=True).stdout
        notes, patches = parse(text)
        return ([dict(n, t=n["t"] - ENDING_AT) for n in notes
                 if ENDING_AT <= n["t"] < ENDING_AT + ENDING_MAX], patches)

    def alone(command):
        text = subprocess.run([harness, rom, str(command), "10", "1"],
                              capture_output=True, text=True, check=True).stdout
        notes, patches = parse(text)
        base = next(n["t"] for n in notes if n["patch"] != PITCH_ONLY)
        return [dict(n, t=n["t"] - base) for n in notes if n["t"] >= base], patches

    def merged(first, first_patches, second, second_patches, offset):
        shift = len(first_patches)
        notes = list(first) + [dict(n, t=n["t"] + offset,
                                    patch=n["patch"] if n["patch"] == PITCH_ONLY else n["patch"] + shift)
                               for n in second]
        return sorted(notes, key=lambda n: n["t"]), list(first_patches) + list(second_patches)

    jingle, jingle_patches = alone(47)
    time_up, time_up_patches = alone(63)
    finish = []
    timeups = []
    for (name, song), ending in zip(SONGS, ENDINGS):
        tail, tail_patches = ending_notes(song, ending)
        for kind, head, head_patches, offset, out_table in (
                ("finish", jingle, jingle_patches, FINISH_TO_ENDING, finish),
                ("timeup", time_up, time_up_patches, 0.0, timeups)):
            notes, patches = merged(head, head_patches, tail, tail_patches, offset)
            label = f"{kind}_{name.lower()}"
            cue_lines(label, notes, patches)
            length = max(n["t"] + n["dur"] for n in notes) + 0.5
            out_table.append(f"    {{arcade_notes_{label}, arcade_patches_{label}, {len(notes)}, {length:.4f}f, 0, 0, {{0}}}},")
            print(f"{name} {kind}: {len(notes)} notes, {length:.1f}s")
    sfx_table = []
    for name, command in SFX:
        text = subprocess.run([harness, rom, str(command), "10", "1"],
                              capture_output=True, text=True, check=True).stdout
        notes, patches, ends, pms_ams, lfo = parse_sfx(text)
        base = next(n["t"] for n in notes if n["patch"] < LEVEL_ONLY)
        notes = [dict(n, t=max(n["t"] - base, 0.0)) for n in notes if n["t"] >= base - 0.02]
        for n in notes:
            if n["patch"] < LEVEL_ONLY and n["dur"] == 0.0:
                raise ValueError(f"{name}: a note outlasts the capture")
        lfo_on = lfo["pmd"] or lfo["amd"]
        if lfo_on and lfo["wave"] != 2:
            raise ValueError(f"{name}: only the triangle LFO is modelled")
        channels = table6502.ym_mask(command)
        label = f"sfx_{name}"
        cue_lines(label, notes, patches)
        end = ", ".join(f"{max(e - base, 0.0):.4f}f" if channels >> c & 1 else "0.0f"
                        for c, e in enumerate(ends))
        pm = ", ".join(str(v) for v in pms_ams)
        sfx_table.append(f"static const ArcadeSfx arcade_{label} = {{arcade_notes_{label}, arcade_patches_{label}, {len(notes)}, "
                         f"{{{end}}}, {channels}, {table6502.priority(command)}, {{{pm}}}, "
                         f"{lfo['rate'] if lfo_on else 0}, {lfo['pmd']}, {lfo['amd']}, {lfo['wave'] if lfo_on else 0}}};")
        print(f"sfx {name} {command:#x}: {len(notes)} events, channels {channels:#x}, priority {table6502.priority(command)}")
    for name, command in POKEY_SFX:
        text = subprocess.run([harness, rom, str(command), "12", "1"],
                              capture_output=True, text=True, check=True).stdout
        events = parse_pokey(text)
        lines.append(f"static const ArcadePokeyEvent arcade_pokey_{name}[] = {{")
        lines.extend(f"    {{{t:.4f}f, {reg}, {value}}}," for t, reg, value in events)
        lines.append("};")
        sfx_table.append(f"static const ArcadePokeyCue arcade_cue_{name} = {{arcade_pokey_{name}, {len(events)}, {events[-1][0] + 0.02:.4f}f}};")
        print(f"pokey {name} {command:#x}: {len(events)} events, {events[-1][0]:.3f}s")
    holds = ", ".join(f"{{{table6502.ym_mask(command)}, {table6502.priority(command)}}}" for _, command in SONGS)
    lines += [*sfx_table, f"static const ArcadeSongHold arcade_song_holds[6] = {{{holds}}};"]
    lines += ["static const ArcadeSong arcade_songs[6] = {", *table, "};",
              f"static const ArcadeSong arcade_dizzy_cue = {{arcade_notes_dizzy, arcade_patches_dizzy, (int)(sizeof(arcade_notes_dizzy) / sizeof(arcade_notes_dizzy[0])), {dizzy_length:.4f}f, 0, 0, {{0}}}};",
              "static const ArcadeSong arcade_finish_cues[6] = {", *finish, "};",
              "static const ArcadeSong arcade_time_up_cues[6] = {", *timeups, "};",
              "", "#endif", ""]
    with open(out, "w") as f:
        f.write("\n".join(lines))


if __name__ == "__main__":
    main()
