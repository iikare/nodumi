#include "script.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <variant>

#include "cie2k.h"
#include "data.h"
#include "define.h"
#include "gl.h"
#include "lerp.h"
#include "log.h"
#include "misc.h"

namespace {

enum class value_type {
  NONE,
  ON_OFF,
  CHOICE,
  NUMBER,
  WHOLE,
  TIME,   // seconds, or a measure if it starts with m
  SIZE,   // two whole numbers with an x between them
  PLACE,  // two whole numbers with a comma between them
  COLOR,
  COLORS,
  FILE,
  TEXT
};

struct choice {
  string name;
  int value;
};

// an option with a number that only counts while a check box is on
struct checked_option {
  OPTION check;
  OPTION amount;
};

// what a value is stored in, empty for settings with code of their own
using target = std::variant<std::monostate, OPTION, checked_option, bool view_settings::*,
                            int view_settings::*, bool controller::*, colorRGB controller::*>;

struct setting {
  string name;
  value_type type;
  string text;
  target place = {};
  vector<choice> choices = {};
  double least = 0;
  double most = 0;
  // how much 1 is in the target
  int unit = 1;
};

struct setting_group {
  string name;
  vector<setting> settings;
};

const vector<setting_group>& get_groups() {
  using enum value_type;
  using view = view_settings;
  constexpr double max_size = 16384;
  static const vector<choice> grids = {{"64", 1}, {"32", 2}, {"16", 4}, {"8", 8}};
  static const vector<setting_group> groups = {
      {"files",
       {{"song", FILE, "MIDI or MKI file to open"},
        {"image", FILE, "background image to open"},
        {"preset", FILE, "MKI file to take settings, colors, and image from"},
        {"script", FILE, "text file with one option per line"}}},
      {"video",
       {{"video", FILE, "record to an MP4 or MKV file without a window, then exit"},
        {"video_fps", WHOLE, "frames per second, default is 60", {}, {}, 1, 240},
        {"start", TIME, "where to start: seconds, minutes:seconds, or a measure (m12)"},
        {"end", TIME, "where the video ends"}}},
      {"window",
       {{"size", SIZE, "size below the menu bar and of the video, default is 1280x720", {}, {}, 16, max_size},
        {"fullscreen", ON_OFF, "start in fullscreen"},
        {"play", ON_OFF, "start playing"}}},
      {"view",
       {{"mode",
         CHOICE,
         "display mode",
         &view::display_mode,
         {{"bar", DISPLAY_BAR},
          {"ball", DISPLAY_BALL},
          {"fft", DISPLAY_FFT},
          {"line", DISPLAY_LINE},
          {"loop", DISPLAY_LOOP},
          {"pulse", DISPLAY_PULSE},
          {"strings", DISPLAY_STRINGS},
          {"orbit", DISPLAY_ORBIT},
          {"tonnetz", DISPLAY_TONNETZ},
          {"voronoi", DISPLAY_VORONOI}}},
        {"orientation",
         CHOICE,
         "which way notes move",
         &view::orientation,
         {{"horizontal", ORIENT_HORIZONTAL}, {"falling", ORIENT_FALLING}}},
        {"zoom", NUMBER, "pixels per second, default is 120, or 30 in voronoi", {}, {}, 1, 10000},
        {"sheet", ON_OFF, "sheet music", &controller::renderSheet},
        {"piano", ON_OFF, "piano", &view::show_piano},
        {"overview", ON_OFF, "overview of the song", &view::show_overview},
        {"now_line", ON_OFF, "now line", &view::now_line},
        {"now_line_place", NUMBER, "percent from the left, or from the bottom if notes fall", {}, {}, 0, 100},
        {"measure_lines", ON_OFF, "measure lines", &view::measure_line},
        {"measure_numbers", ON_OFF, "measure numbers", &view::measure_number},
        {"song_time",
         CHOICE,
         "song time",
         &view::song_time_type,
         {{"relative", SONGTIME_RELATIVE}, {"absolute", SONGTIME_ABSOLUTE}, {"off", SONGTIME_NONE}}},
        {"key_signature", ON_OFF, "key signature", &view::show_key},
        {"tempo", ON_OFF, "tempo", &view::show_tempo},
        {"fps", ON_OFF, "FPS counter", &view::show_fps}}},
      {"colors",
       {{"color_by",
         CHOICE,
         "what note colors depend on",
         &view::color_mode,
         {{"part", COLOR_PART}, {"velocity", COLOR_VELOCITY}, {"tonic", COLOR_TONIC}}},
        {"color_scheme",
         CHOICE,
         "where note colors come from",
         {},
         {{"default", PALETTE_MENU_DEFAULT}, {"background", PALETTE_MENU_FROM_BACKGROUND}}},
        {"color_seed", WHOLE, "number that picks the colors from the background", {}, {}, 0, 1e9},
        {"tonic",
         CHOICE,
         "pitch with the first color",
         {},
         {{"C", 0},
          {"C#", 1},
          {"Db", 1},
          {"D", 2},
          {"D#", 3},
          {"Eb", 3},
          {"E", 4},
          {"F", 5},
          {"F#", 6},
          {"Gb", 6},
          {"G", 7},
          {"G#", 8},
          {"Ab", 8},
          {"A", 9},
          {"A#", 10},
          {"Bb", 10},
          {"B", 11}}},
        {"note_on_colors", COLORS, "sounding notes: one per track or pitch, or from soft to loud"},
        {"note_off_colors", COLORS, "other notes, in the same way"},
        {"cycle_colors", WHOLE, "steps to rotate note colors by", {}, {}, 0, KEY_COUNT},
        {"swap_colors", ON_OFF, "swap colors of sounding and other notes"},
        {"invert_colors", ON_OFF, "invert note, background, and now line colors"},
        {"background_color", COLOR, "background", &controller::bgColor},
        {"now_line_color", COLOR, "now line", &controller::bgNow},
        {"measure_line_color", COLOR, "measure lines", &controller::bgMeasure},
        {"sheet_color", COLOR, "sheet music background", &controller::bgSheet},
        {"sheet_note_color", COLOR, "sheet music notes", &controller::bgSheetNote}}},
      {"image",
       {{"show_image", ON_OFF, "background image", &view::show_image},
        {"image_fit",
         CHOICE,
         "center the image, and fit it to the area below sheet music",
         {},
         {{"width", 0}, {"height", 1}, {"cover", 2}}},
        {"image_scale", NUMBER, "percent of the size of the image", {}, {}, 0.1, 10000},
        {"image_place", PLACE, "top left corner, in pixels", {}, {}, -max_size, max_size},
        {"image_brightness",
         WHOLE,
         "from black to unchanged",
         checked_option{OPTION::SET_DARKEN_IMAGE, OPTION::DARKEN_IMAGE},
         {},
         0,
         255},
        {"image_levels", COLOR, "brightness of the red, green, and blue channels"},
        {"image_black", WHOLE, "level that becomes black", OPTION::LEVEL_BLACK, {}, MIN_BLACK_LEVEL, 255},
        {"image_white", WHOLE, "level that becomes white", OPTION::LEVEL_WHITE, {}, 0, 255},
        {"image_gamma",
         NUMBER,
         "brightness of midtones, default is 1",
         OPTION::LEVEL_GAMMA,
         {},
         MIN_GAMMA / 100.0,
         MAX_GAMMA / 100.0,
         100},
        {"image_output_black",
         WHOLE,
         "level shown for black",
         OPTION::LEVEL_OUT_BLACK,
         {},
         MIN_BLACK_LEVEL,
         255},
        {"image_output_white", WHOLE, "level shown for white", OPTION::LEVEL_OUT_WHITE, {}, 0, 255}}},
      {"effects",
       {{"particles", ON_OFF, "particles", OPTION::PARTICLE},
        {"glow", ON_OFF, "note glow"},
        {"smooth_edges", ON_OFF, "edge smoothing", OPTION::SMOOTH_EDGES},
        {"pedal", ON_OFF, "sustain pedal", OPTION::SHOW_PEDAL},
        {"dynamic_labels", ON_OFF, "label color that fits the background", OPTION::DYNAMIC_LABEL},
        {"shadow", ON_OFF, "drop shadow", OPTION::SHADOW},
        {"shadow_distance", WHOLE, "in pixels at 1280x720", OPTION::SHADOW_DISTANCE, {}, 0, 20},
        {"shadow_angle", WHOLE, "in degrees", OPTION::SHADOW_ANGLE, {}, 0, 360},
        {"overlay_blend", ON_OFF, "overlay blending of the now line", OPTION::NOW_LINE_USE_OVERLAY}}},
      {"notes",
       {{"dynamics", ON_OFF, "dynamics and accents in sheet music", OPTION::SHOW_DYNAMICS},
        {"quantize", CHOICE, "shortest note in sheet music",
         checked_option{OPTION::SET_QUANTIZE, OPTION::QUANTIZE_MIDI}, grids},
        {"follow_tempo", ON_OFF, "follow played tempo", OPTION::FOLLOW_TEMPO_MIDI},
        {"scale_velocity", ON_OFF, "use the whole range of velocity colors", OPTION::SCALE_VELOCITY},
        {"divide_tracks", ON_OFF, "divide a single track between hands", OPTION::TRACK_DIVISION_MIDI},
        {"hand_range",
         CHOICE,
         "widest interval for a hand, 8 is an octave",
         checked_option{OPTION::SET_HAND_RANGE, OPTION::HAND_RANGE},
         {{"8", 12}, {"9", 14}, {"10", 16}, {"11", 17}}},
        {"neural_classifier", ON_OFF, "find hands with the neural classifier", OPTION::USE_LSTM}}},
      {"display modes",
       {{"string_resonance", ON_OFF, "sympathetic strings in strings", OPTION::STRING_RESONANCE},
        {"orbit_sides",
         WHOLE,
         "turns on each side in orbit",
         checked_option{OPTION::SET_ORBIT_SIDES, OPTION::ORBIT_SIDES},
         {},
         1,
         4},
        {"orbit_turn",
         NUMBER,
         "least seconds per turn in orbit, in steps of 0.5",
         checked_option{OPTION::SET_ORBIT_TURN, OPTION::ORBIT_TURN},
         {},
         MIN_ORBIT_TURN / 2.0,
         MAX_ORBIT_TURN / 2.0,
         2},
        {"tonnetz_path", ON_OFF, "chord path in tonnetz", OPTION::TONNETZ_PATH}}},
      {"midi",
       {{"output", TEXT, "part of the name of the output port"},
        {"input", TEXT, "part of the name of the input port"},
        {"live", ON_OFF, "start live play"},
        {"divide_tracks_live", ON_OFF, "divide live notes between hands", OPTION::TRACK_DIVISION_LIVE},
        {"follow_tempo_live", ON_OFF, "follow played tempo in live play", OPTION::FOLLOW_TEMPO_LIVE},
        {"quantize_live", CHOICE, "shortest note in live sheet music", OPTION::QUANTIZE_LIVE, grids}}},
      {"program",
       {{"limit_fps", ON_OFF, "limit FPS to the refresh rate", OPTION::LIMIT_FPS},
        {"gpu_encoder", ON_OFF, "encode videos on an NVIDIA GPU", OPTION::GPU_ENCODER},
        {"cie_function",
         CHOICE,
         "color distance function",
         checked_option{OPTION::SET_CIE_FUNCTION, OPTION::CIE_FUNCTION},
         {{"00", static_cast<int>(cie2k::TYPE::CIE_00)},
          {"94", static_cast<int>(cie2k::TYPE::CIE_94)},
          {"76", static_cast<int>(cie2k::TYPE::CIE_76)}}},
        {"version", NONE, "print the version"},
        {"help", NONE, "print this list"}}},
  };
  return groups;
}

const setting* find_setting(const string& name) {
  for (const setting_group& group : get_groups()) {
    for (const setting& item : group.settings) {
      if (item.name == name) {
        return &item;
      }
    }
  }
  return nullptr;
}

bool needs_value(const setting& item) {
  return item.type != value_type::ON_OFF && item.type != value_type::NONE;
}

bool can_be_off(const setting& item) {
  return item.type == value_type::ON_OFF || std::holds_alternative<checked_option>(item.place);
}

string join_choices(const setting& item) {
  string joined;
  for (const choice& option : item.choices) {
    joined += (joined.empty() ? "" : ", ") + option.name;
  }
  return joined;
}

string format_number(double number) {
  string text = to_string(number);
  text.erase(text.find_last_not_of('0') + 1);
  if (text.ends_with('.')) {
    text.pop_back();
  }
  return text;
}

string find_range(const setting& item) {
  return format_number(item.least) + " to " + format_number(item.most);
}

string find_sample(value_type type) {
  switch (type) {
    using enum value_type;
    case ON_OFF:
      return "[=off]";
    case CHOICE:
    case TEXT:
      return " NAME";
    case NUMBER:
    case WHOLE:
      return " N";
    case TIME:
      return " TIME";
    case SIZE:
      return " WxH";
    case PLACE:
      return " X,Y";
    case COLOR:
      return " RRGGBB";
    case COLORS:
      return " RRGGBB,...";
    case FILE:
      return " FILE";
    default:
      return "";
  }
}

void print_help() {
  std::cout << "usage: " << W_NAME << " [options] [song] [image]\n";
  constexpr size_t column = 32;
  for (const setting_group& group : get_groups()) {
    std::cout << "\n" << group.name << ":\n";
    for (const setting& item : group.settings) {
      string line = "  --" + item.name + find_sample(item.type);
      line.resize(std::max(column, line.size() + 1), ' ');
      line += item.text;
      if (!item.choices.empty()) {
        line += ": " + join_choices(item);
      }
      else if (item.most != 0 && any_of(item.type, value_type::NUMBER, value_type::WHOLE)) {
        line += ", " + find_range(item);
      }
      if (can_be_off(item) && needs_value(item)) {
        line += ", or off";
      }
      std::cout << line << "\n";
    }
  }
}

void print_error(const string& where, const string& message) {
  std::cerr << W_NAME << ": " << where << ": " << message << "\n";
}

string trim(const string& text) {
  constexpr const char* blank = " \t\r";
  const size_t first = text.find_first_not_of(blank);
  return first == text.npos ? "" : text.substr(first, text.find_last_not_of(blank) - first + 1);
}

vector<string> split(const string& text, char separator) {
  vector<string> parts(1);
  for (const char c : text) {
    if (c == separator) {
      parts.emplace_back();
    }
    else {
      parts.back() += c;
    }
  }
  return parts;
}

bool read_number(const string& text, double& number) {
  // from_chars also takes infinity and nan
  if (text.empty() || text.find_first_not_of("-.0123456789") != text.npos) {
    return false;
  }
  const char* end = text.data() + text.size();
  const auto [last, error] = std::from_chars(text.data(), end, number);
  return error == std::errc() && last == end;
}

bool read_numbers(const vector<string>& parts, vector<double>& numbers) {
  for (const string& part : parts) {
    if (!read_number(part, numbers.emplace_back())) {
      return false;
    }
  }
  return true;
}

bool is_within(const setting& item, const vector<double>& numbers, bool whole) {
  return std::ranges::all_of(numbers, [&](double number) {
    return number >= item.least && number <= item.most && (!whole || number == std::floor(number));
  });
}

bool read_time(const string& text, vector<double>& numbers) {
  constexpr size_t max_parts = 3;
  const bool is_measure = text.starts_with('m');
  const vector<string> parts = split(is_measure ? text.substr(1) : text, ':');
  if (parts.size() > max_parts || !read_numbers(parts, numbers) ||
      std::ranges::any_of(numbers, [](double number) { return number < 0; })) {
    return false;
  }
  double total = 0;
  for (const double number : numbers) {
    total = 60 * total + number;
  }
  numbers = {total};
  return !is_measure || (parts.size() == 1 && total >= 1 && total == std::floor(total));
}

bool read_color(string text, vector<colorRGB>& colors) {
  if (text.starts_with('#')) {
    text.erase(0, 1);
  }
  constexpr size_t digits = 6;
  if (text.size() != digits || text.find_first_not_of("0123456789abcdefABCDEF") != text.npos) {
    return false;
  }
  colors.emplace_back(text);
  return true;
}

// empty if the text fits the setting, or else what it should be
string read_value(const setting& item, const string& text, script_value& value) {
  value.text = text;
  if (can_be_off(item) && text == "off") {
    value.is_off = true;
    return "";
  }

  switch (item.type) {
    using enum value_type;
    case NONE:
      return text.empty() ? "" : "no value";
    case ON_OFF:
      return text.empty() || text == "on" ? "" : "on or off";
    case CHOICE: {
      const auto found = std::ranges::find(item.choices, text, &choice::name);
      if (found == item.choices.end()) {
        return "one of " + join_choices(item) + (can_be_off(item) ? ", off" : "");
      }
      value.numbers = {static_cast<double>(found->value)};
      return "";
    }
    case NUMBER:
    case WHOLE: {
      const bool whole = item.type == WHOLE;
      if (!read_numbers({text}, value.numbers) || !is_within(item, value.numbers, whole)) {
        return (whole ? "a whole number from " : "a number from ") + find_range(item);
      }
      return "";
    }
    case TIME:
      return read_time(text, value.numbers) ? "" : "a time like 83.5 or 1:23.5, or a measure like m12";
    case SIZE:
    case PLACE: {
      const bool is_size = item.type == SIZE;
      const vector<string> parts = split(text, is_size ? 'x' : ',');
      if (parts.size() != 2 || !read_numbers(parts, value.numbers) || !is_within(item, value.numbers, true)) {
        return (is_size ? "a size like 1920x1080, each from " : "a place like 40,-20, each from ") +
               find_range(item);
      }
      return "";
    }
    case COLOR:
      return read_color(text, value.colors) ? "" : "a color like FF8000";
    case COLORS:
      for (const string& part : split(text, ',')) {
        if (!read_color(trim(part), value.colors)) {
          return "colors like FF8000,0080FF";
        }
      }
      return "";
    case FILE:
      return text.empty() ? "a path" : "";
    case TEXT:
      return text.empty() ? "a name" : "";
  }
  return "";
}

// returns whether the option changed
bool load_option(OPTION option, int value) {
  if (ctr.option.get(option) == value) {
    return false;
  }
  ctr.option.load(option, value);
  return true;
}

string to_lower(string text) {
  std::ranges::transform(text, text.begin(), [](unsigned char c) { return std::tolower(c); });
  return text;
}

// place of the first port whose name has this in it, or -1
int find_port(const vector<string>& ports, const string& name) {
  const auto found = std::ranges::find_if(
      ports, [&](const string& port) { return to_lower(port).find(to_lower(name)) != string::npos; });
  return found == ports.end() ? -1 : found - ports.begin();
}

}  // namespace

script_mode::outcome script_mode::read(int argc, char* argv[]) {
  // these override scripts, whatever their order
  value_map own;
  bool valid = true;

  for (int i = 1; i < argc; i++) {
    const string argument = argv[i];
    if (!argument.starts_with('-')) {
      const string extension = getExtension(argument);
      if (isValidExtension(extension, PATH_DATA)) {
        own.try_emplace("song", argument);
      }
      else if (isValidExtension(extension, PATH_IMAGE)) {
        own.try_emplace("image", argument);
      }
      else {
        logW(LL_WARN, "invalid path:", argument);
      }
      continue;
    }

    const size_t equals = argument.find('=');
    string name = argument.substr(0, equals);
    name.erase(0, name.starts_with("--") ? 2 : 1);
    std::ranges::replace(name, '-', '_');
    if (name == "help" || name == "h") {
      print_help();
      return outcome::EXIT;
    }
    if (name == "version") {
      std::cout << W_NAME << " " << W_VER << "\n";
      return outcome::EXIT;
    }

    const string where = argument.substr(0, equals);
    const setting* item = find_setting(name);
    string text = equals == argument.npos ? "" : argument.substr(equals + 1);
    if (item != nullptr && needs_value(*item) && equals == argument.npos) {
      if (i + 1 == argc) {
        print_error(where, "needs a value");
        valid = false;
        continue;
      }
      text = argv[++i];
    }
    valid = (name == "script" ? read_script(text) : add(own, name, text, where, "")) && valid;
  }

  for (const auto& [name, value] : own) {
    values.insert_or_assign(name, value);
  }
  return valid && check() ? outcome::RUN : outcome::FAIL;
}

bool script_mode::read_script(const string& path) {
  std::error_code error;
  std::ifstream file(std::filesystem::path(path), std::ios::binary);
  if (!file || std::filesystem::is_directory(path, error)) {
    print_error(path, "unable to open script");
    return false;
  }

  const string folder = std::filesystem::path(path).parent_path().string();
  bool valid = true;
  string line;
  for (int number = 1; std::getline(file, line); number++) {
    line = trim(line);
    if (line.empty() || line.starts_with('#')) {
      continue;
    }
    const size_t equals = line.find('=');
    string name = trim(line.substr(0, equals));
    std::ranges::replace(name, '-', '_');
    const string where = path + ":" + to_string(number) + ": " + name;
    if (any_of(name, "script", "help", "version")) {
      print_error(where, "only works on the command line");
      valid = false;
      continue;
    }
    const string text = equals == line.npos ? "" : trim(line.substr(equals + 1));
    valid = add(values, name, text, where, folder) && valid;
  }
  return valid;
}

bool script_mode::add(value_map& values, const string& name, const string& text, const string& where,
                      const string& folder) {
  const setting* item = find_setting(name);
  if (item == nullptr) {
    print_error(where, "unknown option, see --help");
    return false;
  }
  script_value value;
  const string expected = read_value(*item, text, value);
  if (!expected.empty()) {
    print_error(where, "has to be " + expected);
    return false;
  }
  if (item->type == value_type::FILE) {
    value.text = (std::filesystem::path(folder) / text).string();
  }
  values.insert_or_assign(name, value);
  return true;
}

bool script_mode::check() const {
  bool valid = true;
  const auto expect = [&](bool state, const string& name, const string& message) {
    if (!state) {
      print_error(name, message);
      valid = false;
    }
  };
  const auto has_extension = [&](const string& name, int type) {
    const script_value* path = find(name);
    return path == nullptr || isValidExtension(getExtension(path->text), type);
  };

  expect(has_extension("song", PATH_DATA), "song", "has to be a MIDI or MKI file");
  expect(has_extension("image", PATH_IMAGE), "image", "has to be a PNG or JPG file");
  expect(has_extension("preset", PATH_MKI), "preset", "has to be an MKI file");
  expect(find("image_black") == nullptr || find_number("image_white", 256) > find_number("image_black", 0),
         "image_white", "has to be above image_black");
  if (has_video()) {
    expect(any_of(getExtension(find("video")->text), "mp4", "mkv"), "video", "has to be an MP4 or MKV file");
    expect(find("song") != nullptr || find("preset") != nullptr, "video", "needs a song");
    expect(!is_on("live"), "video", "can't be made in live play");
  }
  return valid;
}

const script_value* script_mode::find(const string& name) const {
  const auto it = values.find(name);
  return it == values.end() ? nullptr : &it->second;
}

bool script_mode::is_on(const string& name) const {
  const script_value* value = find(name);
  return value != nullptr && !value->is_off;
}

double script_mode::find_number(const string& name, double other) const {
  const script_value* value = find(name);
  return value == nullptr ? other : value->numbers[0];
}

std::optional<double> script_mode::find_time(const string& name, double other) const {
  const script_value* value = find(name);
  if (value == nullptr) {
    return other;
  }
  const double number = value->numbers[0];
  if (!value->text.starts_with('m')) {
    return number * UNIT_TPS;
  }
  if (number > ctr.getMeasureCount()) {
    return {};
  }
  return ctr.getStream().measureMap[static_cast<int>(number) - 1].getLocation();
}

point script_mode::get_window_size() const {
  const script_value* size = find("size");
  if (size == nullptr) {
    return {W_WIDTH, W_HEIGHT};
  }
  const int width = size->numbers[0];
  const int height = size->numbers[1];
  return {width, height + ctr.menuHeight};
}

void script_mode::open_files(view_settings& settings) {
  ctr.unattended = has_video();
  const auto drop_missing = [&](const string& name, bool available) {
    if (is_on(name) && !available) {
      logW(LL_WARN, "not available here:", name);
      values.erase(name);
    }
  };
  drop_missing("neural_classifier", ctr.input.lstm_enabled());
  drop_missing("particles", gl_has_compute());

  // some options change how a file is read
  apply(settings);

  const script_value* song = find("song");
  const script_value* preset = find("preset");
  if (preset != nullptr && song != nullptr) {
    preset_loaded = ctr.load(preset->text, settings) != FILE_NONE;
    apply(settings);
  }
  const script_value* first = song != nullptr ? song : preset;
  if (first != nullptr) {
    ctr.open_file.setPending(first->text);
  }
}

void script_mode::set_view(view_settings& settings) {
  // an MKI file has options of its own
  if (apply(settings)) {
    ctr.reload_file();
  }
  if (const script_value* image = find("image")) {
    ctr.image.start_load(image->text);
  }
  ctr.image.finish_load();
}

ACTION script_mode::finish(view_settings& settings) {
  waiting = false;
  if (!ctr.getProgramState()) {
    return ACTION::NONE;
  }

  // opening an image shows it
  apply(settings);
  place_image();
  set_colors(settings);

  if (has_video()) {
    start_video();
    return ACTION::NONE;
  }

  open_ports();
  if (is_on("fullscreen")) {
    ctr.window.set_fullscreen(true);
  }
  const std::optional<double> start = find_time("start", 0);
  if (!start) {
    ctr.show_error("song has no measure " + find("start")->text.substr(1));
  }
  ctr.timeOffset = std::min(start.value_or(0), ctr.getLastTime());
  ctr.run = is_on("play") && ctr.getLastTime() > 0;
  return is_on("live") ? ACTION::LIVEPLAY : ACTION::NONE;
}

bool script_mode::apply(view_settings& settings) const {
  bool changed = false;
  const bool has_levels = std::ranges::any_of(values, [](const auto& entry) {
    const auto* option = std::get_if<OPTION>(&find_setting(entry.first)->place);
    return option != nullptr && any_of(*option, OPTION::LEVEL_BLACK, OPTION::LEVEL_WHITE, OPTION::LEVEL_GAMMA,
                                       OPTION::LEVEL_OUT_BLACK, OPTION::LEVEL_OUT_WHITE);
  });
  if (has_levels && !ctr.option.get(OPTION::USE_LEVELS)) {
    // a preset can have others that are turned off
    ctr.option.reset_levels();
    ctr.option.load(OPTION::USE_LEVELS, true);
  }
  for (const auto& [name, value] : values) {
    const setting& item = *find_setting(name);
    const int amount = value.numbers.empty() ? !value.is_off : lround(value.numbers[0] * item.unit);
    if (const auto* option = std::get_if<OPTION>(&item.place)) {
      changed = load_option(*option, amount) || changed;
    }
    else if (const auto* checked = std::get_if<checked_option>(&item.place)) {
      changed = load_option(checked->check, !value.is_off) || changed;
      if (!value.is_off) {
        changed = load_option(checked->amount, amount) || changed;
      }
    }
    else if (const auto* shown = std::get_if<bool view_settings::*>(&item.place)) {
      settings.*(*shown) = amount;
    }
    else if (const auto* chosen = std::get_if<int view_settings::*>(&item.place)) {
      settings.*(*chosen) = amount;
    }
    else if (const auto* state = std::get_if<bool controller::*>(&item.place)) {
      ctr.*(*state) = amount;
    }
  }
  ctr.update_bars();

  if (find("glow") != nullptr) {
    load_option(get_glow_option(settings.display_mode), is_on("glow"));
  }
  if (const script_value* levels = find("image_levels")) {
    const colorRGB& level = levels->colors[0];
    load_option(OPTION::USE_LEVEL_CONTROL, true);
    load_option(OPTION::LEVEL_CONTROL_R, level.r);
    load_option(OPTION::LEVEL_CONTROL_G, level.g);
    load_option(OPTION::LEVEL_CONTROL_B, level.b);
  }
  if (const script_value* zoom = find("zoom")) {
    double& place = settings.display_mode == DISPLAY_VORONOI ? settings.voronoi_zoom : settings.note_zoom;
    place = zoom->numbers[0] / UNIT_TPS / (is_on("live") ? view_settings::live_zoom : 1);
  }
  if (const script_value* percent = find("now_line_place")) {
    const double ratio = percent->numbers[0] / 100;
    if (settings.orientation == ORIENT_FALLING) {
      settings.fall_now = std::clamp(ratio, 0.001, 0.999);
    }
    else {
      settings.now_line_x = clampValue<double>(ratio * ctr.getWidth(), 1, ctr.getWidth() - 1);
    }
  }
  if (const script_value* tonic = find("tonic")) {
    // the same offset as from setting the tonic to a note of this pitch
    settings.tonic_offset = TONIC_COUNT - 1 - (static_cast<int>(tonic->numbers[0]) + 2) % TONIC_COUNT;
  }
  return changed;
}

void script_mode::place_image() const {
  const script_value* fit = find("image_fit");
  const script_value* scale = find("image_scale");
  const script_value* corner = find("image_place");
  if (!ctr.image.exists() || (fit == nullptr && scale == nullptr && corner == nullptr)) {
    return;
  }

  const point size = ctr.image.get_own_size();
  const int view_height = ctr.getHeight() - ctr.barHeight;
  double shown_scale = ctr.image.get_scale();
  if (fit != nullptr) {
    const double by_width = ctr.getWidth() / static_cast<double>(size.x);
    const double by_height = view_height / static_cast<double>(size.y);
    shown_scale = fit->text == "width"    ? by_width
                  : fit->text == "height" ? by_height
                                          : std::max(by_width, by_height);
  }
  if (scale != nullptr) {
    shown_scale = scale->numbers[0] / 100;
  }

  point place = {ctr.image.getX(), ctr.image.getY()};
  if (corner != nullptr) {
    // counted below the menu bar, which videos leave out
    place = {static_cast<int>(corner->numbers[0]), static_cast<int>(corner->numbers[1]) + ctr.menuHeight};
  }
  else if (fit != nullptr) {
    place.x = lround((ctr.getWidth() - size.x * shown_scale) / 2);
    place.y = ctr.barHeight + lround((view_height - size.y * shown_scale) / 2);
  }
  ctr.image.place(shown_scale, place);
}

void script_mode::set_colors(const view_settings& settings) const {
  const auto set_plain_colors = [&]() {
    for (const auto& [name, value] : values) {
      if (const auto* place = std::get_if<colorRGB controller::*>(&find_setting(name)->place)) {
        ctr.*(*place) = value.colors[0];
      }
    }
    ctr.bg_picked = ctr.bg_picked || find("background_color") != nullptr;
    ctr.optimizeBGColor();
  };
  // colors from an image depend on the background
  set_plain_colors();

  if (const script_value* scheme = find("color_scheme")) {
    if (scheme->text == "default") {
      ctr.reset_colors();
      ctr.undo_image_darken();
    }
    else if (ctr.image.exists()) {
      ctr.color_from_image(settings, find_number("color_seed", 0));
    }
    else {
      ctr.show_error("no image to take colors from");
    }
  }

  vector<colorRGB>& on = ctr.findColorSet(settings.color_mode, true);
  vector<colorRGB>& off = ctr.findColorSet(settings.color_mode, false);
  for (int i = 0; i < find_number("cycle_colors", 0); i++) {
    cycleColorScheme(on, off);
  }
  if (is_on("swap_colors")) {
    swap(on, off);
  }
  if (is_on("invert_colors")) {
    invertColorScheme(ctr.bgColor, ctr.bgNow, on, off);
  }

  // colors named one by one stay as they are
  set_plain_colors();
  const auto fill = [&](vector<colorRGB>& colors, const script_value* given) {
    for (size_t i = 0; given != nullptr && i < colors.size(); i++) {
      const vector<colorRGB>& list = given->colors;
      if (settings.color_mode != COLOR_VELOCITY) {
        colors[i] = list[i % list.size()];
        continue;
      }
      const double place = static_cast<double>(i) / (colors.size() - 1) * (list.size() - 1);
      const size_t before = place;
      colors[i] = colorLERP(list[before], list[std::min(before + 1, list.size() - 1)], place - before);
    }
  };
  fill(on, find("note_on_colors"));
  fill(off, find("note_off_colors"));
}

void script_mode::open_ports() const {
  const auto open = [&](const string& name, auto& ports) {
    const script_value* wanted = find(name);
    if (wanted == nullptr) {
      return;
    }
    const vector<string> names = ports.getPorts();
    const int port = find_port(names, wanted->text);
    if (port == -1) {
      string list;
      for (const string& found : names) {
        list += "\n" + found;
      }
      ctr.show_error("no " + name + " port named " + wanted->text + ", available ports:" + list);
      return;
    }
    ports.openPort(port);
  };
  open("output", ctr.output);
  open("input", ctr.input);
}

void script_mode::start_video() const {
  const std::optional<double> start = find_time("start", 0);
  const std::optional<double> end = find_time("end", std::numeric_limits<double>::max());
  if (!start || !end) {
    ctr.show_error("song has only " + to_string(ctr.getMeasureCount()) + " measures");
    return;
  }
  if (ctr.getLastTime() <= 0) {
    ctr.show_error("song has no notes to record");
    return;
  }
  if (*start >= std::min(*end, ctr.getLastTime())) {
    ctr.show_error("video starts at its end or later");
    return;
  }
  const int fps = find_number("video_fps", video_export::default_fps);
  const string path = find("video")->text;
  if (!ctr.start_video(path, {*start, *end, fps})) {
    ctr.show_error("unable to record " + path);
  }
}
