// SPDX-License-Identifier: GPL-3.0-or-later
//
// What each control of a faceplate does, in plain words, by parameter key:
// the tooltip prints it under the value. The tone-matching units (tone match,
// drum tone match, tonal trim, the finishers) first, then the shared ones.
.pragma library

const words = {
    // --- shared by the tone-matching units ---
    input_db: "Level going into the unit. Turn it down if the meter or the sound clips, up if the effect hears too little.",
    output_db: "Level coming out of the unit, after the processing. Use it to match the loudness with the bypassed sound.",
    mix: "Blend of the processed sound with the original: 0 is all original, 100 is all processed.",
    depth: "How much of the correction is applied. Low is a light touch; high moves the tone all the way to the target.",
    range: "How far, in dB, the unit may boost or cut any single band. A small range keeps it safe and natural.",
    speed: "How fast the correction follows the sound. Slow is smooth and steady; fast reacts to every change.",
    tonal: "Gives more weight to the musical, sustained notes and less to short peaks, so the tone follows the notes, not the noise.",
    target: "The tone the unit steers towards: Neutral (flat balance), Warm (more low end, softer top), Open (more air and presence) or File (a reference you load).",
    low: "Lowest frequency the unit is allowed to correct. Below it nothing is touched.",
    high: "Highest frequency the unit is allowed to correct. Above it nothing is touched.",
    match: "Level match: keeps the loudness the same with the unit in or out, so you judge the tone, not the volume.",
    stereo: "Linked: both sides get the same correction. M/S: the centre and the sides are corrected on their own.",
    // --- tone match (guitar) ---
    eq_low_db: "Boost or cut of the low end (bass, body) after the match.",
    eq_low_mid_db: "Boost or cut of the low-mids (warmth, mud). Cut here to clear a boxy sound.",
    eq_high_mid_db: "Boost or cut of the high-mids (bite, presence). Boost for definition, cut for a smoother sound.",
    eq_high_db: "Boost or cut of the highs (air, sparkle, fizz).",
    gate_threshold_db: "Noise gate: the level under which the sound is muted. Raise it until the hiss between notes is gone, no further.",
    cab_ir: "Adds the speaker cabinet's response, so the match sounds like a miked cab. Turn it off if a cabinet follows this unit.",
    model_variant: "Which engine does the match: Auto picks for you, Model is the most accurate, Eco is lighter on the processor.",
    // --- drum tone match ---
    shape_amount: "Drum shaper: how much the unit reshapes the hit's attack and decay to look like the target.",
    sat_drive_db: "Saturation: warm distortion that thickens the drum. Low adds weight, high adds grit.",
    gate_range_db: "Gate range: how far the gate turns the sound down between hits. Large is a clean cut; small keeps some ring.",
    gate_release_ms: "Gate release: how long the gate takes to close after a hit. Short is tight; long lets the drum ring.",
    transient_attack_db: "Boost or cut of the first instant of the hit (the stick or beater click). Boost for punch.",
    transient_sustain_db: "Boost or cut of the ring after the hit. Cut to dry out a boomy drum, boost for more body.",
    comp_threshold_db: "Compressor: the level above which the drum is turned down. Lower means more compression.",
    comp_ratio: "Compressor: how strongly the loud part is turned down. 2:1 is gentle, 10:1 is heavy.",
    comp_attack_ms: "Compressor attack: how fast it grabs the hit. Slow lets the click through, fast softens it.",
    comp_release_ms: "Compressor release: how fast it lets go. Fast brings the ring back quickly; slow is smoother.",
    eq1_gain_db: "Equalizer band 1: boost or cut at the frequency set by FREQ 1.",
    eq2_gain_db: "Equalizer band 2: boost or cut at the frequency set by FREQ 2.",
    eq3_gain_db: "Equalizer band 3: boost or cut at the frequency set by FREQ 3.",
    eq4_gain_db: "Equalizer band 4: boost or cut at the frequency set by FREQ 4.",
    eq1_freq_hz: "Centre frequency of equalizer band 1 (low end).",
    eq2_freq_hz: "Centre frequency of equalizer band 2 (low-mids).",
    eq3_freq_hz: "Centre frequency of equalizer band 3 (high-mids).",
    eq4_freq_hz: "Centre frequency of equalizer band 4 (top end).",
    voice_blend: "Blends in the matched drum sample under your hit, to thicken it. 0 is only your drum.",
    voice_sensitivity: "How easily a hit triggers the blended sample. Raise it if soft hits are missed, lower it if the bleed triggers.",
    voice_delay_ms: "Delays the blended sample so it lines up with your drum's own hit.",
    voice_polarity: "Flips the polarity of the blended sample. Use it if the drum gets thinner when the sample comes in.",
    aligned: "Lines the sample up in time with your drum automatically, so they add instead of cancelling.",
    timbre_variant: "Picks one of four tone families for the target drum sound. Try them and keep the one that fits.",
    // --- finishers ---
    profile: "The finish applied to the whole mix: each position is a ready-made balance of tone, width and dynamics.",
    open: "Opens the top end and the air of the mix.",
    dynamics: "How much the unit tames the dynamics (loud against quiet) of the mix.",
    width: "Stereo width: below the middle narrows towards mono, above widens.",
    ambience: "Adds a little room and space around the mix.",
    balance: "Tilts the tone between dark (low end) and bright (top end).",
    ceiling: "The highest level the output may reach. Keep it a little under 0 dB so nothing clips.",
    guard: "Turns the output ceiling on, so the level never passes it.",
    // --- de-esser ---
    sensitivity: "How far the esses may rise against the whole voice before they are cut. Turn it up until they are, and the vowels are not. The same setting works on a quiet and on a loud take.",
    detect: "REL compares the esses with the voice, so the level of the track does not matter. ABS starts at a fixed level, as in sessions made before.",
    listen_removed: "Plays only what is being taken away. It should be all S and no word.",
    // --- tube EQ, mid rack ---
    mid_in: "Puts the mid rack in circuit or takes it out. The program rack above is not touched.",
    mid_lo_boost: "Boost in the low mids: body for a snare or a voice, the note of a bass.",
    mid_dip: "Cut in the middle: clears boxiness from drums, makes room for a voice.",
    mid_hi_boost: "Boost in the high mids: the beater of a kick, the bite of a snare, the words of a voice.",
    // --- space and modulation ---
    space: "The kind of room. Classic is the original sound; Plate is dense from the start; Chamber, Room and Hall answer first with their own reflections, on the side the sound came from.",
    size: "How big the space is: the spacing of its echoes, and in the rooms the time to the first reflections. It does not change the decay.",
    spread: "How far apart the left and the right of the effect are. Low is narrow; high is wide.",
    freeze: "Holds the tail for ever and lets nothing new in, until you turn it off.",
    character: "What the repeats go through. Digital leaves them as they are and can grow louder than the input; Clean holds their level; Tape also saturates, darkens and wavers a little more on every pass.",
    wear: "How worn the tape is: more saturation, less treble and more wow and flutter on every repeat.",
    mono_safe: "Stops the widening where the sides would start to cancel in mono. It never makes a band narrower than it came in.",
    voicing_chorus: "Wide keeps the left and the right apart at any number of voices and leaves the lows to the dry sound. Classic is the original sound.",
    low_cut_chorus: "The effect's lows are removed below this point, so a bass note keeps its weight.",
    motion_reverb: "How much the tail drifts. It smooths out the metallic ring; too much sounds like a chorus.",
    // --- tuner ---
    amount: "How much of the pitch is pulled to the note: 0 leaves it as sung, 100 snaps it fully.",
    key: "The key of the song; only notes of its scale are used as targets.",
    scale: "The kind of scale the notes are taken from (chromatic uses every note).",
    reference: "The tuning of A4 in Hz; 440 is the usual standard.",
    range_voice: "The pitch range of the voice or instrument."
};

// Units whose words differ from the shared ones: a key here wins. A band's
// key (b3_depth) is looked up without its band.
const own = {
    console_eq: {
        drive: "How hard the input transformer is driven. The level stays the same: up adds iron colour, mostly in the bass.",
        high_freq: "Where the high band works: 8, 10, 12 or 16 kHz.",
        high_q: "On the shelf, its resonance: above 0.7 a bump at the corner. On the bell, its width.",
        high_bell: "Turns the high band from a shelf into a bell.",
        high_gain: "Boost or cut of the high band.",
        mid_freq: "Where the mid bell works, 360 Hz to 7.2 kHz. OFF takes it out.",
        mid_gain: "Boost or cut of the mid bell.",
        mid_q: "Width of the mid bell: low is wide, high is narrow. The centre gain does not change.",
        low_freq: "Where the low band works: 35, 60, 110 or 220 Hz. OFF takes it out.",
        low_q: "On the shelf, its resonance: above 0.7 a bump at the corner. On the bell, its width.",
        low_bell: "Turns the low band from a shelf into a bell.",
        low_gain: "Boost or cut of the low band.",
        hpf_freq: "High-pass filter, 18 dB an octave, at 50, 80, 160 or 300 Hz. OFF takes it out.",
        hpf_q: "The bump at the high pass's corner: 1.0 is flat, higher boosts just above the corner.",
        eq_in: "Puts the filter and the three bands in circuit or takes them out. The transformer stays.",
        phase: "Flips the polarity. Use it on the second microphone of a drum when the bass thins out.",
        output: "Level after the EQ."
    },
    stereo_lock: {
        strength: "How much of every band's correction is applied: 0 corrects nothing, 100 is what the bands ask for.",
        mix: "Blend of the corrected sound with the original. 0 is the original through the band filters.",
        output: "Level after everything else.",
        threshold: "A side louder than the other by less than this is left alone, in every band.",
        window: "How long the unit listens before it judges a band. Long is steady, short reacts sooner.",
        monitor: "What you hear: the output, its centre, its sides, or only what is being taken out.",
        attack: "How long a correction takes to come in.",
        release: "How long a correction takes to let go once it is not needed.",
        law: "How the correction is computed. Old is how sessions saved before this version sound.",
        balance: "Pulls this band to the centre when one side is louder.",
        max: "The most this band may be shifted, in dB on each side.",
        target: "Narrow this band only while left and right agree less than this: 1 is mono, 0 is unrelated.",
        amount: "Old law: how far the sides may be turned down. 100 % lets them go all the way.",
        bal_depth: "How much of the difference between the sides is corrected: 100 centres the band, 50 goes half way.",
        depth: "How much of the needed narrowing is done: 100 reaches KEEP ABOVE, 50 goes half way in dB.",
        range: "The most the sides of this band may be turned down.",
        solo: "Hear this band alone. Several can be on.",
        comp: "Compresses the centre, the sides, or both together with one gain.",
        comp_thr: "The level above which the band is turned down.",
        comp_ratio: "How strongly it is turned down above the threshold.",
        comp_att: "How fast the compressor reacts.",
        comp_rel: "How fast the compressor lets go.",
        comp_gain: "Level added back after the compressor. On SIDE it makes the band wider."
    },
    bass_mono: {
        freq: "Below this the low end is folded to the centre.",
        slope: "How steeply the sides fall below MONO BELOW. Clean is gentle and never swaps left and right; 12, 18 and 24 go deeper but turn the sides over around the dial.",
        width_low: "How much of the sides is left below MONO BELOW: 0 is mono, 100 is unchanged.",
        width_high: "How much of the sides is left above it: 100 is unchanged, more is wider.",
        clean_law: "Where Clean folds. Up: the sides are 6 dB down at MONO BELOW. Down: about four times lower, as older sessions had it.",
        monitor: "Hear only what is being taken out."
    },
    channel: {
        input: "Level into the strip, before the filters and the dynamics.",
        phase: "Turns the polarity over.",
        hpf_freq: "High pass, 12 dB per octave. OFF at the bottom of the travel.",
        hpf_q: "The bump at the high pass's corner: 0.71 is flat, higher lifts, lower is softer.",
        lpf_freq: "Low pass, 12 dB per octave. OFF at the top of the travel.",
        lpf_q: "The bump at the low pass's corner: 0.71 is flat, higher lifts, lower is softer.",
        filter_pos: "Where the filters act: in the path at the input, in the equaliser, or only on what the dynamics hear.",
        order: "Dynamics then equaliser, or equaliser then dynamics.",
        eq_type: "A reaches 15 dB with Q up to 2.5; B reaches 18 dB with Q up to 4.",
        eq_in: "Switches the four bands in and out.",
        hf_q: "Width of a bell, or the resonance of a shelf. Clockwise is wider.",
        hmf_q: "Width of the bell. Clockwise is wider.",
        lmf_q: "Width of the bell. Clockwise is wider.",
        lf_q: "Width of a bell, or the resonance of a shelf. Clockwise is wider.",
        hf_bell: "Bell instead of shelf on the high band.",
        lf_bell: "Bell instead of shelf on the low band.",
        comp_in: "Switches the compressor in.",
        comp_ratio: "How hard the compressor holds what is over the threshold; the top is a limiter.",
        comp_threshold: "Level over which the compressor acts.",
        comp_release: "How fast the compressor lets go.",
        comp_fast: "Attack of 3 ms instead of 30 ms.",
        comp_soft: "Soft or hard knee.",
        comp_lin_release: "Release at a steady number of dB per second instead of a curve.",
        comp_makeup: "Gain after the compressor.",
        comp_mix: "Blend of the compressed and the uncompressed sound.",
        link: "Both sides get the same compressor and gate reduction.",
        gate_in: "Switches the gate or expander in.",
        gate_threshold: "Level under which the gate closes.",
        gate_range: "The most the gate takes away.",
        gate_release: "How fast the gate closes.",
        gate_mode: "Gate shuts below the threshold; expand turns down gently, 2 to 1.",
        gate_fast: "Opens in 0.1 ms instead of 1.5 ms.",
        gate_hold: "How long the gate stays open after the level falls.",
        gate_hysteresis: "How far under the threshold the level must fall before the gate closes.",
        external_sc: "The dynamics listen to the side chain input.",
        listen: "Hear what the dynamics hear.",
        output: "Level out of the strip."
    },
    resonance: {
        sharpness: "How narrow each cut is: low is wide and gentle, high takes out only the ringing itself.",
        detect: "How far a frequency must stand out of what is around it before it is lowered. Raise it to act on the worst only.",
        max_cut: "The most any frequency is ever lowered, in dB."
    }
};

// The unit with words of its own, told by a parameter only it has. `has` answers for a key.
function unit(has) {
    return has("filter_pos") ? "channel" : has("high_bell") ? "console_eq" : has("scale") ? "tuner" : has("b1_bal_depth") ? "stereo_lock" : has("clean_law") ? "bass_mono"
         : has("max_cut") ? "resonance" : has("voices") ? "chorus" : has("predelay") ? "reverb" : "";
}

// A band's own controls, by what follows the band in the key ("bell1_range").
const bandWords = {
    _type: "The band's shape: bell, low shelf, high shelf or notch. A notch has no gain.",
    _place: "Which part of the stereo signal the band works on: all of it, the middle (MID) or what differs between left and right (SIDE).",
    _range: "Makes the band dynamic: how far its gain moves when its region gets loud. Minus cuts, plus boosts, 0 dB is a fixed band.",
    _threshold: "The level of the band's own region above which its gain starts to move.",
    _attack: "How fast the band moves when its region gets louder than the threshold.",
    _release: "How fast the band goes back to its set gain.",
    _listen: "Plays only the part of the incoming sound this band works on. It is never in a bounce and is not saved with the session."
};

function help(key, plugin) {
    if (own[plugin] !== undefined) {
        const word = own[plugin][key.replace(/^b[1-6]_/, "")];
        if (word !== undefined) return word;
    }
    if (words[key] === undefined && /^(hpf|lpf|low_shelf|high_shelf|bell[1-4])_/.test(key)) {
        const tail = key.substring(key.lastIndexOf("_"));
        if (bandWords[tail] !== undefined) return bandWords[tail];
    }
    if (key === "range" && plugin === "tuner") return words.range_voice;
    // A key that means something else on another unit has words of its own.
    const other = words[key + "_" + plugin];
    if (other !== undefined) return other;
    return words[key] !== undefined ? words[key] : "";
}
