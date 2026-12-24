#pragma once
// Plain-words hover help for every control (shown when the ? button is on).
#include <juce_core/juce_core.h>
#include "Params.h"

namespace edenhelp
{
inline const std::map<juce::String, juce::String>& table()
{
    static const std::map<juce::String, juce::String> t = {
        // garden panels
        { "strings", "Panel I: plucked and bowed wires. Sets how loud the strings are." },
        { "springs", "Panel II: metal springs and coils. Inharmonic, clangy, with a 'boing' chirp. Sets how loud they are." },
        { "plates", "Panel III: wood and brass bodies. Sets how loud they are; Material picks wood or brass." },
        { "sample", "Panel IV: your own sound, played across the keyboard (C5 in FL plays it at its own pitch). Sets how loud the raw sample is. With Excite on, it still rings the other panels even at 0%." },
        { "excite", "How the garden is played. Pluck = picked wire, Strike = mallet hit, Bow = held friction (sustains while the key is down), Wind = blown air (soft, breathy swells)." },
        { "hardness", "Pick or mallet hardness. Low = soft, round and dark. High = sharp, bright attack." },
        { "attack", "Fade-in time. Use it with Bow or Wind for slow swells." },
        { "decay", "How long the strings, springs and plates ring after they're hit, in seconds." },
        { "release", "How long the sound takes to die away after you let go of the key." },
        { "material", "Plates only. Low = wood (short, warm knock). High = brass (long, rich, bell-like ring)." },
        { "smpExcite", "On: your sample physically rings the Strings, Springs and Plates, like tapping the real garden. Off: the sample just plays alongside them." },
        { "smpLoop", "Loops the sample while the key is held. Off plays it once." },
        { "smpMatch", "On: Eden finds the sample's pitch (or its strongest tone, for taps and scrapes) and shifts it by up to half an octave so it lands on the key you play. Then the sample and the strings, springs and plates it rings are in tune. Off: C5 plays the sample exactly as recorded." },
        { "smpTune", "Shifts the sample up or down in semitones. Use it if Pitch Match guessed wrong, or to tune by ear. Double-click to reset." },
        // Garden engine
        { "engine", "Garden: physical models of the strings, sprung bars, plates and the box they sit in (new). Classic: Eden's original sound, kept exactly as it was. Projects made before the Garden engine open in Classic." },
        { "mallet", "What Strike hits with. Felt: soft and round. Rubber: thuddy. Wood: clacky. Metal: bright and pingy. Playing harder gives a shorter, brighter hit, like a real mallet." },
        { "pressure", "Bow: how hard the bow presses. Light gives a pure, airy tone; heavy gives a gritty, scratchy one." },
        { "wind", "Wind: how fast the air flows over the wires. Faster air makes them sing higher harmonics of the note, like an aeolian harp." },
        { "gust", "Wind: how much the wind wanders. More gusts make the wires jump between harmonics." },
        { "hitPos", "Where the objects are struck, plucked or bowed: from the edge to the middle. Hitting near the edge is thin and bright; the middle is fuller and hollow." },
        { "micPos", "Where the contact mic sits on the objects and the box. Moving it changes which resonances you hear, and spreads the stereo." },
        { "stiffness", "Strings: how stiff the wire is. Stiffer wires stretch their overtones apart, from harp to piano wire to metallic clang." },
        { "glide", "Strings: hard hits start slightly sharp and glide down to pitch, like a slack guitar string or a tom." },
        { "boing", "Bars on springs: how much of the spring's 'boing' chirp you hear." },
        { "wobble", "Bars on springs: how much the bar swings on its spring after a hit, moving toward and away from the mic." },
        { "shape", "Panel III's shape. Plate: flat metal sheet. Bowl: a singing bowl that beats and hums. Bell: church-bell partials. Membrane: a drum skin. Tube: a hollow pipe." },
        { "tone", "Brightness of every object: left is darker, right is brighter, without making it louder." },
        { "box", "How much the wooden box the garden is built into rings along and is heard." },
        { "coupling", "How much the strings share their bridge: they ring into each other, beat, and fade in two stages like piano strings." },
        { "sympathy", "Sympathetic strings tuned to Key and Tuning: they ring along when the garden plays, like a sitar." },
        { "symKey", "Key of the sympathetic strings." },
        { "symChord", "How the sympathetic strings are tuned: octaves, fifths, a chord, or a pentatonic set." },
        { "rattle", "Loose parts: the bars and the box buzz against their mounts when they swing hard." },
        { "smpMode", "Panel IV in the Garden engine. Play: the sample plays back. Object: Eden turns the sample into an object made of its own resonances, which you can strike, bow or blow at any note. Both: the two together." },
        // EDN FX resonator
        { "resOn", "Turns on the resonator: your audio rings garden objects tuned to Key and Tuning, before the Alters." },
        { "resObject", "What your audio rings: strings, bars, a plate, a singing bowl or a bell." },
        { "resKey", "Key the resonator is tuned to." },
        { "resOct", "Octave of the resonator's lowest note." },
        { "resChord", "How the resonator's four notes are tuned: octaves, fifths, a chord, or a pentatonic set." },
        { "resDecay", "How long the resonator rings, in seconds." },
        { "resMaterial", "Low: wood (highs die fast). High: metal or glass (everything rings)." },
        { "resMix", "Blend of your dry audio and the ringing objects." },
        { "ui.page", "Panels: the garden's objects and how they're played. Physics: how the objects are built and played. Box: the box, sympathetic strings and rattle." },
        // mic / input
        { "micGain", "Preamp gain. 0% mutes, 100% is unity, up to 400% drives it hot (watch the PEAK light)." },
        { "micDrive", "Preamp crunch: a starved, gritty saturation before the Alters. 0% is clean." },
        { "contactEq", "Contact-mic voicing: cuts rumble and lifts the presence range, like the Garden's mic preamp. Turn it off for a flat, untouched input." },
        { "bodyTone", "Darkens the sound before the Alters. 100% is fully open." },
        { "bodyRes", "Adds the woody resonances of the instrument's body. Body Tone moves them up and down." },
        // global
        { "routing", "How the three Alters connect. Parallel: each gets the garden and they're mixed. 2 + 1: 1A feeds 1B, with Alter 2 alongside. Series: 1A into 1B into 2, one long chain." },
        { "freeze", "Grabs a short loop of what's playing and keeps it going under everything else. Also locks Infinite Reverb." },
        { "freezeLen", "Length of the Freeze loop, in seconds." },
        { "sync", "Locks delay times and glitch slices to your project tempo. Off: times are free, in milliseconds." },
        { "outGain", "Final volume." },
        { "bypass", "Turns the whole effect off; you hear your input untouched." },
        // alters (shared by the three slots)
        { "alter.on", "Turns this Alter on. Off passes the sound straight through." },
        { "alter.mode", "Which effect this Alter runs. Click a cell of the hexagon, like the copper hexagon on the hardware." },
        { "alter.gain", "Input gain into this Alter. 0% mutes it, above 100% drives it hot (the PEAK light shows clipping)." },
        { "alter.mix", "Blend of the dry sound and this Alter's effect." },
        { "alter.x", "First effect control; what it does depends on the effect (its name is shown above the knob)." },
        { "alter.y", "Second effect control; what it does depends on the effect (its name is shown above the knob)." },
        { "alter.filter", "Each effect's own filter: tone, damping or a sweepable cutoff, depending on the effect." },
        { "alter.clock", "Runs the effect's DSP slower, like the hardware's clock knob: lower = longer times, lower pitch on held tails, and gritty, aliased sound. Turning it while tails ring bends their pitch. Not tempo sync." },
        // ui
        { "ui.logo", "Settings that apply to every Eden window: default size, help tips, and the settings folder." },
        { "ui.preset", "Pick a preset: sorted by style. Your own presets are at the bottom." },
        { "ui.save", "Save the current sound as your own preset." },
        { "ui.prev", "Previous preset." },
        { "ui.next", "Next preset." },
        { "ui.help", "Turns these hover tips on or off." },
        { "ui.undo", "Undo (Ctrl+Z): steps back through your last changes: knobs, presets, loaded samples." },
        { "ui.redo", "Redo (Ctrl+Shift+Z or Ctrl+Y): steps forward again after an undo." },
        { "ui.load", "Load a sound file (WAV, AIFF, FLAC, MP3, OGG) into Panel IV. You can also drag a file onto the panel." },
        { "ui.wave", "The loaded sample, with the pitch Eden found in it (bottom left). Drag a sound file here to replace it." },
        { "ui.clear", "Removes the sample from Panel IV." },
        { "ui.micPeak", "Lights up red when the preamp is clipping. Turn Mic Gain down if it stays lit." },
        { "ui.alterPeak", "Lights up red when this Alter's input is clipping. Turn its Gain down if it stays lit." },
        { "ui.hex", "Click a cell to pick this Alter's effect (1-7)." },
        // effect-specific X / Y / Filter (shown on the knob for the selected effect)
        { "fx.Long Delay", "X: delay time (or note length with Sync). Y: feedback, up to near-endless looping. Filter: darkens (left) or thins (right) the repeats." },
        { "fx.Granular Delay", "X: grain length. Y: which pitch intervals the grains pick (unison -> octaves -> fifths -> wide). Filter: tone." },
        { "fx.Huge Plate", "X: decay length. Y: size and pre-delay. Filter: damping (left = dark tail)." },
        { "fx.Shimmer", "X: decay length. Y: how much octave-up shimmer builds in the tail. Filter: damping." },
        { "fx.Dist + Filter", "X: drive (folds over at the top). Y: filter type, low-pass -> band-pass -> high-pass. Filter: cutoff." },
        { "fx.Pitch Delay", "X: pitch of each repeat, in semitones (-12 to +12). Y: feedback, so repeats keep stepping in pitch. Filter: tone." },
        { "fx.Stutter Glitch", "X: slice length. Y: chaos (how often it stutters, reverses, tape-stops). Filter: tone." },
        { "fx.Analog Delay", "X: delay time. Y: feedback. Filter: darkness of the repeats, like a bucket-brigade chip." },
        { "fx.Infinite Reverb", "X: decay; all the way up captures the reverb forever. Y: size and movement. Filter: low-pass (left) or high-pass (right)." },
        { "fx.Choral Reverb", "X: decay length. Y: chorus depth and speed. Filter: damping." },
        { "fx.Palindrome", "X: length of each repeat. Y: feedback. Repeats alternate forward and backward. Filter: tone." },
        { "fx.Time Stretch", "X: how much slower the sound is stretched (1x to 8x), pitch unchanged. Y: grain size (small = grainy, large = smooth). Filter: tone." },
        { "fx.Pitch Shift", "X: pitch in semitones (-12 to +12). Y: feedback, stacking more shifted copies. Filter: tone." },
        { "fx.Stretch Glitch", "X: chaos (random speed jumps, reverse, repeats). Y: grain size. Filter: tone." },
    };
    return t;
}

inline juce::String helpFor (const juce::String& id)
{
    const auto& t = table();
    auto it = t.find (eden::helpKeyFor (id));
    return it != t.end() ? it->second : juce::String();
}
} // namespace edenhelp
