#pragma once

#include <vector>

// Tutte le scorciatoie di Sol DAW, per Help → Keyboard shortcuts. Quando se ne aggiunge una nel codice
// va scritta anche qui. I gruppi sono nell'ordine in cui compaiono nella finestra.
namespace Shortcuts
{
    struct Shortcut
    {
        const char* group;
        const char* action;
        const char* keys;
    };

    inline const std::vector<Shortcut>& all()
    {
        static const std::vector<Shortcut> shortcuts {
            { "Song",        "New",                                 "Ctrl+N" },
            { "Song",        "Open",                                "Ctrl+O" },
            { "Song",        "Save",                                "Ctrl+S" },
            { "Song",        "Save as",                             "Ctrl+Shift+S" },
            { "Song",        "Import a MIDI file",                  "Ctrl+I" },
            { "Song",        "Export audio",                        "Ctrl+Shift+E" },
            { "Song",        "Settings",                            "Ctrl+," },
            { "Song",        "Manual (at the chapter of where you are)", "F1" },
            { "Song",        "AI chat (open and close)",            "F2" },
            { "Song",        "Quit",                                "Ctrl+Q" },

            { "Menu",        "File",                                "Alt+F" },
            { "Menu",        "Edit",                                "Alt+E" },
            { "Menu",        "View",                                "Alt+V" },
            { "Menu",        "Settings",                            "Alt+S" },
            { "Menu",        "Help",                                "Alt+H" },

            { "Transport",   "Play / Stop",                         "Space" },
            { "Transport",   "Record",                              "R" },
            { "Transport",   "Go to the start / end of the song",   "Home / End" },
            { "Transport",   "A/B: your song or the reference",     "Ctrl+R" },

            { "Tracks",      "New MIDI track",                      "Ctrl+T" },
            { "Tracks",      "New audio track",                     "Ctrl+Shift+T" },
            { "Tracks",      "Undo",                                "Ctrl+Z" },
            { "Tracks",      "Redo",                                "Ctrl+Y  or  Ctrl+Shift+Z" },
            { "Tracks",      "Copy a clip by dragging it",          "Ctrl + drag" },

            { "Clip",        "Cut",                                 "Ctrl+X" },
            { "Clip",        "Copy",                                "Ctrl+C" },
            { "Clip",        "Paste (at the playback line)",        "Ctrl+V" },
            { "Clip",        "Duplicate",                           "Ctrl+D" },
            { "Clip",        "Split where you clicked",             "Ctrl+E" },
            { "Clip",        "Delete",                              "Del" },

            { "View",        "Library",                             "Ctrl+Alt+B" },
            { "View",        "Search the Library",                  "Ctrl+F" },
            { "View",        "Bottom panel",                        "Ctrl+Alt+L" },
            { "View",        "Mixer",                               "Ctrl+Alt+M" },
            { "View",        "Next page of the panel",              "Shift+Tab" },

            { "Piano roll",  "Select all",                          "Ctrl+A" },
            { "Piano roll",  "Cut, Copy, Paste",                    "Ctrl+X, Ctrl+C, Ctrl+V" },
            { "Piano roll",  "Duplicate",                           "Ctrl+D" },
            { "Piano roll",  "Delete",                              "Del" },
            { "Piano roll",  "Up / down a semitone",                "Arrow up / down" },
            { "Piano roll",  "Up / down an octave",                 "Shift+Arrow up / down" },
            { "Piano roll",  "Move left / right",                   "Arrow left / right" },
            { "Piano roll",  "Quantize",                            "Q" },
            { "Piano roll",  "Clear the selection",                 "Esc" },

            { "Tracker",     "Write / view only",                   "Esc" },
            { "Tracker",     "Move the cursor",                     "Arrows" },
            { "Tracker",     "Bar up / down",                       "Page Up / Page Down" },
            { "Tracker",     "Start / end of the clip",             "Home / End" },
            { "Tracker",     "Notes (bottom row, from C)",          "Z S X D C V G B H N J M" },
            { "Tracker",     "Notes (top row, octave above)",       "Q 2 W 3 E R 5 T 6 Y 7 U" },
            { "Tracker",     "Note OFF",                            "A" },
            { "Tracker",     "Velocity and delay",                  "0 ... 9" },
            { "Tracker",     "Clear",                               "Del" },

            { "Library",     "Move in the list",                    "Arrows" },
            { "Library",     "Put on the selected track",           "Enter" },

            { "Manual",      "Search the manual",                   "Ctrl+F" },
            { "Manual",      "Back to the previous chapter",        "Alt+Arrow left" },
            { "Manual",      "Scroll the page",                     "Arrows, Page Up / Page Down, Space" },
            { "Manual",      "Close",                               "Esc" },
        };

        return shortcuts;
    }
}
