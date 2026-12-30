#pragma once

#include <algorithm>
#include <vector>

#include "aghcpenum.h"

using std::find;
using std::is_enum;
using std::vector;

template <class T>
class enumChecker {
 public:
  enumChecker() : items(0), itemsLastFrame(0) {
    static_assert(is_enum<T>::value, "class requires an enum type");
  }

  void add(T item) {
    if (!contains(item)) {
      items.push_back(item);
    }
  }

  void clear() {
    itemsLastFrame = items;
    items.clear();
  }

  bool contains(T item) const { return find(items.begin(), items.end(), item) != items.end(); }

  template <class... U>
  bool contains(T item, T next, U... rest) const {
    return contains(item) || contains(next, rest...);
  }

  bool containsLastFrame(T item) const {
    return find(itemsLastFrame.begin(), itemsLastFrame.end(), item) != itemsLastFrame.end();
  }

  template <class... U>
  bool containsLastFrame(T item, T next, U... rest) const {
    return containsLastFrame(item) || containsLastFrame(next, rest...);
  }

 private:
  vector<T> items;
  vector<T> itemsLastFrame;
};

enum class ASSET { FONT, RENDER_TEXTURE, TEXTURE, SHADER, IMAGE, MODEL, NONE };

enum lerpType {
  INT_LINEAR,
  INT_ILINEAR,
  INT_QUADRATIC,
  INT_IQUADRATIC,
  INT_SSTEP,
  INT_CIRCULAR,
  INT_ICIRCULAR,
  INT_SINE,
  INT_ISINE
};

enum fileType { FILE_MIDI, FILE_MKI, FILE_NONE };

enum pathType { PATH_DATA, PATH_IMAGE, PATH_MKI, PATH_NONE };

enum selectType {
  SELECT_BG,
  SELECT_LINE,
  SELECT_NOTE,
  SELECT_SHEET,
  SELECT_SHEET_NOTE,
  SELECT_MEASURE,
  SELECT_IMAGE,
  SELECT_NONE
};

enum displayType {
  DISPLAY_BAR,
  DISPLAY_BALL,
  DISPLAY_FFT,
  DISPLAY_LINE,
  DISPLAY_LOOP,
  DISPLAY_PULSE,
  DISPLAY_STRINGS,
  DISPLAY_ORBIT,
  DISPLAY_TONNETZ,
  DISPLAY_VORONOI,
  DISPLAY_NONE
};

// which way the notes move
enum orientationType { ORIENT_HORIZONTAL, ORIENT_FALLING };

enum menuType { TYPE_MAIN, TYPE_SUB, TYPE_RIGHT, TYPE_RIGHTSUB, TYPE_COLOR };

enum menuContentType {
  CONTENT_FILE,
  CONTENT_EDIT,
  CONTENT_VIEW,
  CONTENT_DISPLAY,
  CONTENT_ORIENTATION,
  CONTENT_SONG,
  CONTENT_MIDI,
  CONTENT_INPUT,
  CONTENT_OUTPUT,
  CONTENT_COLOR,
  CONTENT_SCHEME,
  CONTENT_INFO,
  CONTENT_PALETTE,
  CONTENT_RIGHT,
  CONTENT_IMAGE,
  CONTENT_COLORSELECT,
  CONTENT_NONE,
};

enum class IMAGE_ALIGN { TOP, BOTTOM, LEFT, RIGHT, CENTER };

enum songTimeType { SONGTIME_RELATIVE, SONGTIME_ABSOLUTE, SONGTIME_NONE };

enum hoverType {
  HOVER_NOW,
  HOVER_NOTE,
  HOVER_IMAGE,
  HOVER_MEASURE,
  HOVER_LINE,
  HOVER_SHEET,
  HOVER_OVERVIEW,
  HOVER_MENU,
  HOVER_DIALOG,
  HOVER_BG,  // default, should not be added
  HOVER_NONE
};

enum colorType { COLOR_PART, COLOR_VELOCITY, COLOR_TONIC };

enum imageType { IMAGE_PNG, IMAGE_JPG, IMAGE_NONE };

// in ratios of TPQ
enum noteType {
  NOTE_LARGE,        // 0  |  8 (fake)
  NOTE_WHOLE_DOT,    // 1  |  6
  NOTE_WHOLE,        // 2  |  4
  NOTE_HALF_DOT,     // 3  |  3
  NOTE_HALF,         // 4  |  2
  NOTE_QUARTER_DOT,  // 5  |  1.5
  NOTE_QUARTER,      // 6  |  1
  NOTE_8_DOT,        // 7  |  0.75
  NOTE_8,            // 8  |  0.5
  NOTE_16_DOT,       // 9  |  0.375
  NOTE_16,           // 10 |  0.25
  NOTE_32,           // 11 |  0.125
  NOTE_64,           // 12 |  0.0625
  NOTE_NONE          // no numerical mapping
};

enum accidentalType { ACC_NATURAL, ACC_SHARP, ACC_FLAT, ACC_NONE, ACC_DSHARP, ACC_DFLAT };

enum keySignatureType {
  KEYSIG_C,
  KEYSIG_CSHARP,
  KEYSIG_DFLAT,
  KEYSIG_D,
  KEYSIG_EFLAT,
  KEYSIG_E,
  KEYSIG_F,
  KEYSIG_FSHARP,
  KEYSIG_GFLAT,
  KEYSIG_G,
  KEYSIG_AFLAT,
  KEYSIG_A,
  KEYSIG_BFLAT,
  KEYSIG_B,
  KEYSIG_CFLAT,
  KEYSIG_NONE
};

enum staveType { STAVE_TREBLE, STAVE_BASS, STAVE_NONE };

enum clefType { CLEF_TREBLE, CLEF_BASS };

enum flagType { FLAGTYPE_STEM, FLAGTYPE_8, FLAGTYPE_16, FLAGTYPE_32, FLAGTYPE_64, FLAGTYPE_NONE };

enum flagDirType { FLAG_UP, FLAG_DOWN, FLAG_NONE };

enum class ACTION {
  OPEN,
  OPEN_IMAGE,
  CLOSE,
  CLOSE_IMAGE,
  SAVE,
  SAVE_AS,
  RELOAD,
  EXIT,
  SHEET,
  INFO,
  FILE_INFO,
  PREFERENCES,
  LIVEPLAY,
  CHANGE_MODE,
  FLIP_DIRECTION,
  SET_COLOR,
  FIT_IMAGE_WIDTH,
  FIT_IMAGE_HEIGHT,
  RESIZE_WINDOW_WIDTH,
  RESIZE_WINDOW_HEIGHT,
  NAV_HOME,         // gg
  NAV_END,          // G
  NAV_SET_MEASURE,  // #G
  NAV_NEXT,
  NAV_NEXT_FAST,
  NAV_NEXT_MEASURE,
  NAV_PREV,
  NAV_PREV_FAST,
  NAV_PREV_MEASURE,
  NAV_SPACE,
  NAV_ZOOM_IN,
  NAV_ZOOM_OUT,
  NAV_ZOOM_WHEEL,
  NAV_ZOOM_IMAGE,
  NAV_SET_ZOOM,  // :z#
  EXPORT_VIDEO,
  FULLSCREEN,
  NONE
};

enum class OPTION {
  TRACK_DIVISION_LIVE,
  TRACK_DIVISION_MIDI,
  SET_HAND_RANGE,
  USE_LSTM,
  HAND_RANGE,
  SET_DARKEN_IMAGE,
  DARKEN_IMAGE,
  SET_CIE_FUNCTION,
  CIE_FUNCTION,
  DYNAMIC_LABEL,
  PARTICLE,
  SCALE_VELOCITY,
  SHADOW,
  SHADOW_DISTANCE,
  SHADOW_ANGLE,
  NOW_LINE_USE_OVERLAY,
  USE_LEVEL_CONTROL,
  LEVEL_CONTROL_R,
  LEVEL_CONTROL_G,
  LEVEL_CONTROL_B,
  USE_LEVELS,
  LEVEL_BLACK,
  LEVEL_WHITE,
  LEVEL_GAMMA,  // in hundredths
  LEVEL_OUT_BLACK,
  LEVEL_OUT_WHITE,
  LIMIT_FPS,
  SET_QUANTIZE,
  QUANTIZE_LIVE,
  QUANTIZE_MIDI,
  SMOOTH_EDGES,
  GLOW,
  GPU_ENCODER,
  FOLLOW_TEMPO_LIVE,
  FOLLOW_TEMPO_MIDI,
  SET_ORBIT_SIDES,
  ORBIT_SIDES,
  SET_ORBIT_TURN,
  ORBIT_TURN,  // least length of a turn, in half seconds
  TONNETZ_PATH,
  STRING_RESONANCE,
  SHOW_PEDAL,
  SHOW_DYNAMICS,
  BAR_GLOW,
  NONE
};

enum class DIA_OPT { CHECK_ONLY, SLIDER, SUBBOX, NONE };

enum class langType {
  LANG_EN,
  LANG_NONE,
};

enum class PREF { P1, P2, P3, P4, NONE };

enum class FILE_PAGE { FILE, NOTES, PITCHES, TRACKS, MEASURES, NONE };

enum class DIALOG { PREFERENCES = 0, FILE = 1, INFO = 2, NONE = -1 };

enum panelType {

  MENU_INACTIVE = -1,

  FILE_MENU_FILE = 0,
  FILE_MENU_OPEN_FILE = 1,
  FILE_MENU_OPEN_IMAGE = 2,
  FILE_MENU_SAVE = 3,
  FILE_MENU_SAVE_AS = 4,
  FILE_MENU_EXPORT_VIDEO = 5,
  FILE_MENU_CLOSE_FILE = 6,
  FILE_MENU_CLOSE_IMAGE = 7,
  FILE_MENU_RELOAD = 8,
  FILE_MENU_EXIT = 9,

  EDIT_MENU_EDIT = 0,
  EDIT_MENU_SHEET_MUSIC = 1,
  EDIT_MENU_PREFERENCES = 2,

  VIEW_MENU_VIEW = 0,
  VIEW_MENU_DISPLAY_MODE = 1,
  VIEW_MENU_ORIENTATION = 2,
  VIEW_MENU_SONG_TIME = 3,
  VIEW_MENU_KEY_SIGNATURE = 4,
  VIEW_MENU_TEMPO = 5,
  VIEW_MENU_NOW_LINE = 6,
  VIEW_MENU_MEASURE_LINE = 7,
  VIEW_MENU_MEASURE_NUMBER = 8,
  VIEW_MENU_BACKGROUND = 9,
  VIEW_MENU_OVERVIEW = 10,
  VIEW_MENU_PIANO = 11,
  VIEW_MENU_FPS = 12,

  DISPLAY_MENU_DEFAULT = 0,
  DISPLAY_MENU_BALL = 1,
  DISPLAY_MENU_FFT = 2,
  DISPLAY_MENU_LINE = 3,
  DISPLAY_MENU_LOOP = 4,
  DISPLAY_MENU_PULSE = 5,
  DISPLAY_MENU_STRINGS = 6,
  DISPLAY_MENU_ORBIT = 7,
  DISPLAY_MENU_TONNETZ = 8,
  DISPLAY_MENU_VORONOI = 9,

  ORIENTATION_MENU_HORIZONTAL = 0,
  ORIENTATION_MENU_FALLING = 1,

  SONG_MENU_RELATIVE = 0,
  SONG_MENU_ABSOLUTE = 1,

  MIDI_MENU_MIDI = 0,
  MIDI_MENU_INPUT = 1,
  MIDI_MENU_OUTPUT = 2,
  MIDI_MENU_LIVE_PLAY = 3,

  COLOR_MENU_COLOR = 0,
  COLOR_MENU_COLOR_BY = 1,
  COLOR_MENU_COLOR_SCHEME = 2,
  COLOR_MENU_SWAP_COLORS = 3,
  COLOR_MENU_CYCLE_COLORS = 4,
  COLOR_MENU_INVERT_COLOR_SCHEME = 5,

  SCHEME_MENU_PART = 0,
  SCHEME_MENU_VELOCITY = 1,
  SCHEME_MENU_TONIC = 2,

  INFO_MENU_INFO = 0,
  INFO_MENU_PROGRAM_INFO = 1,
  INFO_MENU_FILE_INFO = 2,
  INFO_MENU_HELP = 3,

  PALETTE_MENU_DEFAULT = 0,
  PALETTE_MENU_FROM_BACKGROUND = 1,

  IMAGE_MENU_FILL = 0,
  IMAGE_MENU_FIT = 1,
  IMAGE_MENU_FIT_WIDTH = 2,
  IMAGE_MENU_FIT_HEIGHT = 3,
  IMAGE_MENU_OWN_SIZE = 4,
  IMAGE_MENU_CENTER = 5,
  IMAGE_MENU_TOP = 6,
  IMAGE_MENU_BOTTOM = 7,
  IMAGE_MENU_LEFT = 8,
  IMAGE_MENU_RIGHT = 9,
  IMAGE_MENU_COLORS = 10,
  IMAGE_MENU_REPLACE = 11,
  IMAGE_MENU_HIDE = 12,
  IMAGE_MENU_REMOVE = 13,
};
