// FH Clarity: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: PB Kit\I18N.md.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter (Host und Editor)
        { "param.amount",     "Amount",       "Stärke" },
        { "param.tone",       "Tone",         "Ton" },
        { "param.focus",      "Focus",        "Fokus" },
        { "param.speed",      "Speed",        "Tempo" },
        { "param.maxBoost",   "Max Boost",    "Max. Boost" },
        { "param.lo",         "Region Low",   "Bereich ab" },
        { "param.hi",         "Region High",  "Bereich bis" },
        { "param.levelMatch", "Level Match",  "Pegel angleichen" },
        { "param.delta",      "Delta",        "Delta" },
        { "param.output",     "Output",       "Output" },

        // Oberfläche (Profi-Linie, ProEditor.h)
        { "label.input",       "Input",                "Eingang" },
        { "label.output",      "Output",               "Ausgang" },
        { "label.regionHint",  "Drag region edges",    "Bereichsgrenzen ziehen" },
        { "label.deltaHint",   "Delta · boost only",   "Delta · nur die Anhebung" },

        // Tooltips
        { "tip.display",  "Spectrum: input (grey), output (line), the filled area is what Clarity adds. Outside the region it stays untouched",
                          "Spektrum: Eingang (grau), Ausgang (Linie), die Fläche ist das, was Clarity hinzufügt. Außerhalb des Bereichs bleibt alles unberührt" },
        { "tip.region",   "Drag to set the region, double-click resets",
                          "Ziehen legt den Bereich fest, Doppelklick setzt zurück" },
        { "tip.amount",   "How strongly masked details are lifted",
                          "Wie stark verdeckte Details angehoben werden" },
        { "tip.maxBoost", "Upper limit for the lift of a single band",
                          "Obergrenze der Anhebung eines einzelnen Bands" },
        { "tip.focus",    "Low = broad, smooth lift; high = fine, detailed lift",
                          "Niedrig = breit und weich; hoch = fein und detailliert" },
        { "tip.speed",    "How fast the lift follows the signal",
                          "Wie schnell die Anhebung dem Signal folgt" },
        { "tip.tone",     "Tilts the effect towards highs (+) or lows (−)",
                          "Neigt die Wirkung zu den Höhen (+) oder Tiefen (−)" },

        // Preset-Kategorien
        { "cat.master", "Mastering",  "Mastering" },
        { "cat.mix",    "Mix",        "Mix" },
        { "cat.repair", "Repair",     "Reparieren" },

        // Werks-Presets
        { "preset.subtle",   "Subtle Clarity",     "Dezent klarer" },
        { "preset.master",   "Clear Master",       "Klarer Master" },
        { "preset.air",      "More Air",           "Mehr Luft" },
        { "preset.dense",    "Dense Mix Detail",   "Details im dichten Mix" },
        { "preset.vocal",    "Vocal Presence",     "Gesang präsenter" },
        { "preset.mud",      "Lift Out of the Mud","Aus dem Matsch holen" },
        { "preset.acoustic", "Acoustic Detail",    "Akustik-Details" },
        { "preset.drums",    "Drum Detail",        "Drum-Details" },
        { "preset.dull",     "Revive Dull Highs",  "Dumpfe Höhen beleben" },
        { "preset.lofi",     "Restore Lo-Fi",      "Lo-Fi auffrischen" },
    };
    return table;
}
