#pragma once
// Scales for entering melodies (v0.28): the project's key and scale, which
// notes are in it, and the nearest note in it to any other.

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>
#include <vector>

namespace drums {

struct ScaleDef {
    const char* group;
    const char* name;
    std::vector<int> steps;   // semitones above the key note, within an octave
};

inline const std::vector<ScaleDef>& scaleList() {
    static const std::vector<ScaleDef> s = {
        { "Major and minor", "Major (Ionian)", { 0, 2, 4, 5, 7, 9, 11 } },
        { "Major and minor", "Natural Minor (Aeolian)", { 0, 2, 3, 5, 7, 8, 10 } },
        { "Major and minor", "Harmonic Minor", { 0, 2, 3, 5, 7, 8, 11 } },
        { "Major and minor", "Melodic Minor", { 0, 2, 3, 5, 7, 9, 11 } },
        { "Modes", "Dorian", { 0, 2, 3, 5, 7, 9, 10 } },
        { "Modes", "Phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
        { "Modes", "Lydian", { 0, 2, 4, 6, 7, 9, 11 } },
        { "Modes", "Mixolydian", { 0, 2, 4, 5, 7, 9, 10 } },
        { "Modes", "Locrian", { 0, 1, 3, 5, 6, 8, 10 } },
        { "Pentatonic and blues", "Major Pentatonic", { 0, 2, 4, 7, 9 } },
        { "Pentatonic and blues", "Minor Pentatonic", { 0, 3, 5, 7, 10 } },
        { "Pentatonic and blues", "Egyptian (Suspended)", { 0, 2, 5, 7, 10 } },
        { "Pentatonic and blues", "Blues", { 0, 3, 5, 6, 7, 10 } },
        { "Pentatonic and blues", "Major Blues", { 0, 2, 3, 4, 7, 9 } },
        { "Japanese", "Yo", { 0, 2, 5, 7, 9 } },
        { "Japanese", "In (Miyako-bushi)", { 0, 1, 5, 7, 8 } },
        { "Japanese", "Hirajoshi", { 0, 2, 3, 7, 8 } },
        { "Japanese", "Iwato", { 0, 1, 5, 6, 10 } },
        { "Japanese", "Kumoi", { 0, 2, 3, 7, 9 } },
        { "Japanese", "Ryukyu", { 0, 4, 5, 7, 11 } },
        { "Jazz", "Lydian Dominant", { 0, 2, 4, 6, 7, 9, 10 } },
        { "Jazz", "Altered (Super Locrian)", { 0, 1, 3, 4, 6, 8, 10 } },
        { "Jazz", "Bebop Dominant", { 0, 2, 4, 5, 7, 9, 10, 11 } },
        { "Jazz", "Bebop Major", { 0, 2, 4, 5, 7, 8, 9, 11 } },
        { "Jazz", "Dorian b2", { 0, 1, 3, 5, 7, 9, 10 } },
        { "Around the world", "Phrygian Dominant", { 0, 1, 4, 5, 7, 8, 10 } },
        { "Around the world", "Double Harmonic", { 0, 1, 4, 5, 7, 8, 11 } },
        { "Around the world", "Hungarian Minor", { 0, 2, 3, 6, 7, 8, 11 } },
        { "Around the world", "Neapolitan Minor", { 0, 1, 3, 5, 7, 8, 11 } },
        { "Around the world", "Neapolitan Major", { 0, 1, 3, 5, 7, 9, 11 } },
        { "Around the world", "Persian", { 0, 1, 4, 5, 6, 8, 11 } },
        { "Around the world", "Pelog (approx.)", { 0, 1, 3, 7, 8 } },
        { "Around the world", "Slendro (approx.)", { 0, 2, 5, 7, 9 } },
        { "Symmetric", "Whole Tone", { 0, 2, 4, 6, 8, 10 } },
        { "Symmetric", "Diminished (whole-half)", { 0, 2, 3, 5, 6, 8, 9, 11 } },
        { "Symmetric", "Diminished (half-whole)", { 0, 1, 3, 4, 6, 7, 9, 10 } },
        { "Symmetric", "Augmented", { 0, 3, 4, 7, 8, 11 } },
        { "Symmetric", "Prometheus", { 0, 2, 4, 6, 9, 10 } },
        { "Symmetric", "Chromatic", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
    };
    return s;
}

inline const ScaleDef& scaleAt(int i) {
    const auto& l = scaleList();
    return l[size_t(std::clamp(i, 0, int(l.size()) - 1))];
}

// note names: middle C (60) is C3, as in the rest of DS-Unit
inline std::string pitchClassName(int pc) {
    static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n[((pc % 12) + 12) % 12];
}
inline std::string noteName(int note) {
    return pitchClassName(note) + std::to_string(note / 12 - 2);
}

inline bool inScale(int note, int root, int scale) {
    const int pc = (((note - root) % 12) + 12) % 12;
    const auto& st = scaleAt(scale).steps;
    return std::find(st.begin(), st.end(), pc) != st.end();
}

// The nearest note in the scale (a note halfway between two goes down).
inline int snapToScale(int note, int root, int scale) {
    if (inScale(note, root, scale)) return note;
    for (int d = 1; d < 12; ++d) {
        if (inScale(note - d, root, scale)) return note - d;
        if (inScale(note + d, root, scale)) return note + d;
    }
    return note;
}

// A chord's name from its notes (v0.29): "Am", "Fmaj7", "C/E" when another
// of its notes is lowest, or the lowest note and how many more ("C3+2") when
// it isn't a chord with a name. One note: its name.
inline std::string chordName(std::vector<int> notes) {
    if (notes.empty()) return {};
    std::sort(notes.begin(), notes.end());
    if (notes.size() == 1) return noteName(notes[0]);
    struct Shape { const char* suffix; std::vector<int> pcs; };
    static const std::vector<Shape> shapes = {
        { "", { 0, 4, 7 } }, { "m", { 0, 3, 7 } }, { "dim", { 0, 3, 6 } }, { "aug", { 0, 4, 8 } },
        { "sus2", { 0, 2, 7 } }, { "sus4", { 0, 5, 7 } }, { "5", { 0, 7 } },
        { "7", { 0, 4, 7, 10 } }, { "maj7", { 0, 4, 7, 11 } }, { "m7", { 0, 3, 7, 10 } }, { "m7b5", { 0, 3, 6, 10 } },
        { "dim7", { 0, 3, 6, 9 } }, { "mMaj7", { 0, 3, 7, 11 } }, { "6", { 0, 4, 7, 9 } }, { "m6", { 0, 3, 7, 9 } },
        { "add9", { 0, 2, 4, 7 } }, { "madd9", { 0, 2, 3, 7 } }, { "9", { 0, 2, 4, 7, 10 } }, { "maj9", { 0, 2, 4, 7, 11 } },
        { "m9", { 0, 2, 3, 7, 10 } }, { "7sus4", { 0, 5, 7, 10 } },
    };
    std::vector<int> pcs;
    for (int n : notes) { const int pc = ((n % 12) + 12) % 12; if (std::find(pcs.begin(), pcs.end(), pc) == pcs.end()) pcs.push_back(pc); }
    const int bass = ((notes[0] % 12) + 12) % 12;
    // try the lowest note as the root first, then the others (an inversion)
    std::vector<int> roots { bass };
    for (int pc : pcs) if (pc != bass) roots.push_back(pc);
    for (int root : roots) {
        std::vector<int> rel;
        for (int pc : pcs) rel.push_back(((pc - root) % 12 + 12) % 12);
        std::sort(rel.begin(), rel.end());
        for (const auto& sh : shapes)
            if (sh.pcs == rel) {
                std::string n = pitchClassName(root) + sh.suffix;
                if (root != bass) n += "/" + pitchClassName(bass);
                return n;
            }
    }
    return noteName(notes[0]) + "+" + std::to_string(int(notes.size()) - 1);
}

} // namespace drums
