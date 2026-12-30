#pragma once
// clang-format off
#define LABEL_LANG_EN unordered_map<string, string> { \
                        {"FILE_MENU_FILE",                      "File"}, \
                        {"FILE_MENU_OPEN_FILE",                 "Open File"}, \
                        {"FILE_MENU_OPEN_IMAGE",                "Open Image"}, \
                        {"FILE_MENU_SAVE",                      "Save"}, \
                        {"FILE_MENU_SAVE_AS",                   "Save As"}, \
                        {"FILE_MENU_EXPORT_VIDEO",              "Export Video"}, \
                        {"FILE_MENU_CLOSE_FILE",                "Close File"}, \
                        {"FILE_MENU_CLOSE_IMAGE",               "Close Image"}, \
                        {"FILE_MENU_RELOAD",                    "Reload File"}, \
                        {"FILE_MENU_EXIT",                      "Exit"}, \
                        {"EDIT_MENU_EDIT",                      "Edit"}, \
                        {"EDIT_MENU_ENABLE_SHEET_MUSIC",        "Enable Sheet Music"}, \
                        {"EDIT_MENU_DISABLE_SHEET_MUSIC",       "Disable Sheet Music"}, \
                        {"EDIT_MENU_PREFERENCES",               "Preferences"}, \
                        {"VIEW_MENU_VIEW",                      "View"}, \
                        {"VIEW_MENU_DISPLAY_MODE",              "Display Mode:"}, \
                        {"VIEW_MENU_ORIENTATION",               "Orientation:"}, \
                        {"VIEW_MENU_SHOW_SONG_TIME",            "Show Song Time:"}, \
                        {"VIEW_MENU_HIDE_SONG_TIME",            "Hide Song Time"}, \
                        {"VIEW_MENU_SHOW_KEY_SIGNATURE",        "Show Key Signature"}, \
                        {"VIEW_MENU_HIDE_KEY_SIGNATURE",        "Hide Key Signature"}, \
                        {"VIEW_MENU_SHOW_TEMPO",                "Show Tempo"}, \
                        {"VIEW_MENU_HIDE_TEMPO",                "Hide Tempo"}, \
                        {"VIEW_MENU_HIDE_NOW_LINE",             "Hide Now Line"}, \
                        {"VIEW_MENU_SHOW_NOW_LINE",             "Show Now Line"}, \
                        {"VIEW_MENU_HIDE_MEASURE_LINE",         "Hide Measure Line"}, \
                        {"VIEW_MENU_SHOW_MEASURE_LINE",         "Show Measure Line"}, \
                        {"VIEW_MENU_HIDE_MEASURE_NUMBER",       "Hide Measure Number"}, \
                        {"VIEW_MENU_SHOW_MEASURE_NUMBER",       "Show Measure Number"}, \
                        {"VIEW_MENU_HIDE_BACKGROUND",           "Hide Background"}, \
                        {"VIEW_MENU_SHOW_BACKGROUND",           "Show Background"}, \
                        {"VIEW_MENU_SHOW_OVERVIEW",             "Show Overview"}, \
                        {"VIEW_MENU_HIDE_OVERVIEW",             "Hide Overview"}, \
                        {"VIEW_MENU_SHOW_PIANO",                "Show Piano"}, \
                        {"VIEW_MENU_HIDE_PIANO",                "Hide Piano"}, \
                        {"VIEW_MENU_SHOW_FPS",                  "Show FPS"}, \
                        {"VIEW_MENU_HIDE_FPS",                  "Hide FPS"}, \
                        {"DISPLAY_MENU_DEFAULT",                "Bar"}, \
                        {"DISPLAY_MENU_BALL",                   "Ball"}, \
                        {"DISPLAY_MENU_FFT",                    "FFT"}, \
                        {"DISPLAY_MENU_LINE",                   "Line"}, \
                        {"DISPLAY_MENU_LOOP",                   "Loop"}, \
                        {"DISPLAY_MENU_PULSE",                  "Pulse"}, \
                        {"DISPLAY_MENU_STRINGS",                "Strings"}, \
                        {"DISPLAY_MENU_ORBIT",                  "Orbit"}, \
                        {"DISPLAY_MENU_TONNETZ",                "Tonnetz"}, \
                        {"DISPLAY_MENU_VORONOI",                "Voronoi"}, \
                        {"ORIENTATION_MENU_HORIZONTAL",         "Horizontal"}, \
                        {"ORIENTATION_MENU_FALLING",            "Falling"}, \
                        {"SONG_MENU_RELATIVE",                  "Relative"}, \
                        {"SONG_MENU_ABSOLUTE",                  "Absolute"}, \
                        {"MIDI_MENU_MIDI",                      "Midi"}, \
                        {"MIDI_MENU_INPUT",                     "Input"}, \
                        {"MIDI_MENU_OUTPUT",                    "Output"}, \
                        {"MIDI_MENU_ENABLE_LIVE_PLAY",          "Enable Live Play"}, \
                        {"MIDI_MENU_DISABLE_LIVE_PLAY",         "Disable Live Play"}, \
                        {"COLOR_MENU_COLOR",                    "Color"}, \
                        {"COLOR_MENU_COLOR_BY",                 "Color By:"}, \
                        {"COLOR_MENU_COLOR_SCHEME",             "Color Scheme:"}, \
                        {"COLOR_MENU_SWAP_COLORS",              "Swap Colors"}, \
                        {"COLOR_MENU_CYCLE_COLORS",             "Cycle Colors"}, \
                        {"COLOR_MENU_INVERT_COLOR_SCHEME",      "Invert Color Scheme"}, \
                        {"SCHEME_MENU_PART",                    "Part"}, \
                        {"SCHEME_MENU_VELOCITY",                "Velocity"}, \
                        {"SCHEME_MENU_TONIC",                   "Tonic"}, \
                        {"INFO_MENU_INFO",                      "Info"}, \
                        {"INFO_MENU_PROGRAM_INFO",              "Program Info"}, \
                        {"INFO_MENU_FILE_INFO",                 "File Info"}, \
                        {"INFO_MENU_HELP",                      "Help"}, \
                        {"PALETTE_MENU_DEFAULT",                "Default"}, \
                        {"PALETTE_MENU_FROM_BACKGROUND",        "From Background"}, \
                        {"RIGHT_MENU_INFO",                     "Info"}, \
                        {"RIGHT_MENU_CHANGE_PART_COLOR",        "Change Part Color"}, \
                        {"RIGHT_MENU_CHANGE_LINE_COLOR",        "Change Line Color"}, \
                        {"RIGHT_MENU_CHANGE_COLOR",             "Change Color"}, \
                        {"RIGHT_MENU_CHANGE_NOTE_COLOR",        "Change Note Color"}, \
                        {"RIGHT_MENU_SET_TONIC",                "Set Tonic"}, \
                        {"IMAGE_MENU_FILL",                     "Fill Window"}, \
                        {"IMAGE_MENU_FIT",                      "Fit Window"}, \
                        {"IMAGE_MENU_FIT_WIDTH",                "Fit Width"}, \
                        {"IMAGE_MENU_FIT_HEIGHT",               "Fit Height"}, \
                        {"IMAGE_MENU_OWN_SIZE",                 "Original Size"}, \
                        {"IMAGE_MENU_CENTER",                   "Center"}, \
                        {"IMAGE_MENU_TOP",                      "Move to Top"}, \
                        {"IMAGE_MENU_BOTTOM",                   "Move to Bottom"}, \
                        {"IMAGE_MENU_LEFT",                     "Move to Left"}, \
                        {"IMAGE_MENU_RIGHT",                    "Move to Right"}, \
                        {"IMAGE_MENU_COLORS",                   "Colors from Image"}, \
                        {"IMAGE_MENU_REPLACE",                  "Replace Image"}, \
                        {"IMAGE_MENU_HIDE",                     "Hide Image"}, \
                        {"IMAGE_MENU_REMOVE",                   "Remove Image"}, \
                        {"RIGHT_MENU_EMPTY",                    "Empty"}, \
                        {"COLORSELECT_COLOR_SELECT",            "Color Select"}, \
                        {"GET_SONG_INFO_TRACK",                 "Track"}, \
                        {"GET_LABEL_MAJOR",                     "Major"}, \
                        {"GET_LABEL_MINOR",                     "Minor"}, \
                        {"WIN_WARN_MSG_EXPERIMENTAL",           "WARNING: windows version is experimental"}, \
                        {"INFO_BOX_BUILD_FLAGS",                "Flags:"}, \
                        {"INFO_BOX_BUILD_DATE",                 "Build Date:"}, \
                        {"INFO_BOX_VER",                        "Ver."}, \
                        {"INFO_BOX_LICENSE_GPL3",               "Licensed under GPLv3"}, \
                        {"DROP_LABEL",                          "Drop to open"}, \
                        {"DROP_FILE",                           "MIDI/MKI"}, \
                        {"DROP_IMAGE",                          "Image"}, \
                        {"PREF_LABEL",                          "Preferences"}, \
                        {"PREF_P1",                             "Display"}, \
                        {"PREF_P2",                             "Effects"}, \
                        {"PREF_P3",                             "Image"}, \
                        {"PREF_P4",                             "Modes"}, \
                        {"PREF_TRACK_DIVIDE_LIVE",              "Adaptive Track Division (live)"}, \
                        {"PREF_TRACK_DIVIDE_MIDI",              "Adaptive Track Division (file)"}, \
                        {"PREF_FOLLOW_TEMPO_LIVE",              "Follow Played Tempo (live)"}, \
                        {"PREF_FOLLOW_TEMPO_MIDI",              "Follow Played Tempo (file)"}, \
                        {"PREF_HAND_RANGE",                     "Custom Hand Range"}, \
                        {"PREF_USE_LSTM",                       "Use Neural Classifier"}, \
                        {"PREF_QUANTIZE",                       "Quantization Threshold"}, \
                        {"PREF_QUANTIZE_MIDI",                  "(file)"}, \
                        {"PREF_QUANTIZE_LIVE",                  "(live)"}, \
                        {"PREF_IMAGE_DARKEN",                   "Darken Background Image"}, \
                        {"PREF_IMAGE_BRIGHTNESS",               "Brightness"}, \
                        {"PREF_DYNAMIC_LABEL",                  "Dynamic Label Color"}, \
                        {"PREF_CIE_FUNCTION",                   "Set CIE Distance Function"}, \
                        {"PREF_PARTICLE",                       "Enable Particle Effects"}, \
                        {"PREF_SCALE_VELOCITY",                 "Use Scaled Velocities"}, \
                        {"PREF_SHOW_DYNAMICS",                  "Show Dynamics"}, \
                        {"PREF_SHOW_PEDAL",                     "Show Sustain Pedal"}, \
                        {"PREF_SMOOTH_EDGES",                   "Enable Edge Smoothing"}, \
                        {"PREF_GLOW",                           "Enable Note Glow"}, \
                        {"PREF_SHADOW",                         "Enable Drop Shadow"}, \
                        {"PREF_SHADOW_DISTANCE",                "Distance"}, \
                        {"PREF_SHADOW_ANGLE",                   "Angle"}, \
                        {"PREF_NOW_LINE_USE_OVERLAY",           "Enable Overlay Blend Mode"}, \
                        {"PREF_LEVEL_CONTROL",                  "Enable Level Control (RGB)"}, \
                        {"PREF_LEVEL_RED",                      "Red"}, \
                        {"PREF_LEVEL_GREEN",                    "Green"}, \
                        {"PREF_LEVEL_BLUE",                     "Blue"}, \
                        {"PREF_LEVELS",                         "Enable Levels"}, \
                        {"PREF_LEVEL_BLACK",                    "Input Black"}, \
                        {"PREF_LEVEL_WHITE",                    "Input White"}, \
                        {"PREF_LEVEL_GAMMA",                    "Gamma"}, \
                        {"PREF_LEVEL_OUT_BLACK",                "Output Black"}, \
                        {"PREF_LEVEL_OUT_WHITE",                "Output White"}, \
                        {"PREF_LIMIT_FPS",                      "Limit FPS"}, \
                        {"PREF_GPU_ENCODER",                    "Export Video with GPU"}, \
                        {"PREF_STRING_RESONANCE",               "Enable Sympathetic Strings"}, \
                        {"PREF_ORBIT_SIDES",                    "Show Nearby Measures"}, \
                        {"PREF_ORBIT_TURN",                     "Group Short Measures"}, \
                        {"PREF_ORBIT_TURN_LENGTH",              "Least Turn Length"}, \
                        {"PREF_TONNETZ_PATH",                   "Show Chord Path"}, \
                        {"PREF_MODE_EMPTY",                     "No options"}, \
                        {"FILE_INFO_LABEL",                     "Information"}, \
                        {"FILE_P1",                             "File"}, \
                        {"FILE_P2",                             "Notes"}, \
                        {"FILE_P3",                             "Pitches"}, \
                        {"FILE_P4",                             "Tracks"}, \
                        {"FILE_P5",                             "Measures"}, \
                        {"FILE_NONE",                           "No file"}, \
                        {"FILE_NO_NOTES",                       "No notes"}, \
                        {"FILE_PATH",                           "Path"}, \
                        {"FILE_TYPE",                           "Format"}, \
                        {"FILE_LIVE",                           "Live Input"}, \
                        {"FILE_SIZE",                           "Size"}, \
                        {"FILE_MODIFIED",                       "Modified"}, \
                        {"FILE_RESOLUTION",                     "Resolution"}, \
                        {"FILE_LENGTH",                         "Length"}, \
                        {"FILE_MEASURE_COUNT",                  "Measure Count"}, \
                        {"FILE_TRACK_COUNT",                    "Track Count"}, \
                        {"FILE_NOTE_COUNT",                     "Note Count"}, \
                        {"FILE_TIME_SIGNATURE",                 "Time Signature"}, \
                        {"FILE_KEY_SIGNATURE",                  "Key Signature"}, \
                        {"FILE_TEMPO",                          "Tempo"}, \
                        {"FILE_TEXT_1",                         "Text"}, \
                        {"FILE_TEXT_2",                         "Copyright"}, \
                        {"FILE_TEXT_3",                         "Title"}, \
                        {"FILE_TEXT_5",                         "Lyrics"}, \
                        {"FILE_TEXT_6",                         "Marker"}, \
                        {"FILE_TEXT_7",                         "Cue"}, \
                        {"FILE_PERCUSSION",                     "Percussion Notes"}, \
                        {"FILE_DENSITY",                        "Notes per Second"}, \
                        {"FILE_MOST_DENSITY",                   "Most in a Second"}, \
                        {"FILE_POLYPHONY",                      "Average Polyphony"}, \
                        {"FILE_MOST_POLYPHONY",                 "Highest Polyphony"}, \
                        {"FILE_NOTE_LENGTH",                    "Average Length"}, \
                        {"FILE_SHORTEST",                       "Shortest Length"}, \
                        {"FILE_LONGEST",                        "Longest Length"}, \
                        {"FILE_VELOCITY_RANGE",                 "Velocity Range"}, \
                        {"FILE_MEAN_VELOCITY",                  "Average Velocity"}, \
                        {"FILE_PEDAL",                          "Pedal Presses"}, \
                        {"FILE_VELOCITIES",                     "Velocities"}, \
                        {"FILE_LENGTHS",                        "Lengths (s)"}, \
                        {"FILE_PITCH_RANGE",                    "Pitch Range"}, \
                        {"FILE_MEAN_PITCH",                     "Average Pitch"}, \
                        {"FILE_KEYS_USED",                      "Keys Used"}, \
                        {"FILE_MOST_PLAYED",                    "Most Played Key"}, \
                        {"FILE_KEYS",                           "Keys"}, \
                        {"FILE_PITCHES",                        "Pitches"}, \
                        {"FILE_TRACK",                          "Track"}, \
                        {"FILE_RIGHT_HAND",                     "Right Hand"}, \
                        {"FILE_LEFT_HAND",                      "Left Hand"}, \
                        {"FILE_NAME",                           "Name"}, \
                        {"FILE_INSTRUMENT",                     "Instrument"}, \
                        {"FILE_NOTES",                          "Notes"}, \
                        {"FILE_VELOCITY",                       "Velocity"}, \
                        {"FILE_MEASURE",                        "Measure"}, \
                        {"FILE_TIME",                           "Time"}, \
                        {"",                                    ""}, \
                      }
// clang-format on
