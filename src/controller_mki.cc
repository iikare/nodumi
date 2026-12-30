#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "controller.h"
#include "define.h"
#include "log.h"
#include "misc.h"

// layout of an MKI file, with numbers in the byte order of x86 and colors as three bytes of rgb
//
// 0x00:[7:4]  major version
// 0x00:[3:0]  minor version, as a letter
// 0x01:[7:7]  now line
// 0x01:[6:6]  fps
// 0x01:[5:5]  image display
// 0x01:[4:4]  sheet music
// 0x01:[3:3]  measure lines
// 0x01:[2:2]  measure numbers
// 0x01:[1:1]  whether an image is part of the file
// 0x01:[0:0]  key signature
// 0x02:[7:7]  tempo
// 0x02:[6:5]  horizontal, falling, falling with a piano, or horizontal with one (v1f)
// 0x02:[4:4]  overview (v1f)
// 0x0A:[7:4]  color mode
// 0x0A:[3:0]  display mode, as a place in saved_modes
// 0x0B:[7:4]  song time type
// 0x0B:[3:0]  tonic offset
// 0x0C-0x0F   size of the window the image was placed in, two 16 bit integers, 0 in older files (v1f)
// 0x10-0x11   options, see option_flag
// 0x12:[7:2]  hand range
// 0x12:[1:0]  CIE function
// 0x13        image brightness
// 0x14-0x16   level of the red, green, and blue channels
// 0x17-0x18   shadow angle
// 0x19:[7:2]  shadow distance
// 0x19:[1:0]  quantization of live play, as a power of two in 64ths
// 0x1A:[1:0]  quantization of files, as a power of two in 64ths
// 0x1B-0x1D   now line color (v1d)
// 0x1E-0x20   measure line color (v1d)
// 0x21-0x23   sheet color (v1d)
// 0x24-0x27   now line position, float as a fraction of the width (v1d)
// 0x28        options, see option_flag
// 0x29        options, see option_flag
// 0x29:[6:5]  DISPLAY_ORBIT measures on each side, less one (v1f)
// 0x29:[2:2]  whether the background color was picked (v1f)
// 0x2A-0x2C   sheet note color (v1f)
// 0x2D:[7:7]  whether DISPLAY_ORBIT groups short measures (v1f)
// 0x2D:[4:0]  least length of its turns in half seconds, or 0 in older files (v1f)
// 0x30-0x33   DISPLAY_VORONOI zoom, float in pixels per 1 / ZOOM_TPS seconds, 0 in older files
// 0x34-0x37   now line position of falling notes, float as a fraction of the way up (v1f)
// 0x38        input black of the image (v1f)
// 0x39        input white (v1f)
// 0x3A-0x3B   gamma in hundredths, or 0 in older files (v1f)
// 0x3C        output black (v1f)
// 0x3D        output white (v1f)
// 0x3E        how far input black is below 0 (v1f)
// 0x3F        how far output black is below 0 (v1f)
// 0x40-0x43   zoom, float in pixels per 1 / ZOOM_TPS seconds
// 0x44-0x47   image position, two 16 bit integers
// 0x48-0x4B   image scale, float
// 0x4C-0x4F   default image scale, float
// 0x50-0x57   mean value and color count of the image, not read
// 0x58-0x9F   tonic colors, on then off
// 0xA0-0x39F  velocity colors, on then off
// 0x3A0-0x3A2 background color
// 0x3A3-0x3A6 number of track colors in each set
//
// followed by the track colors, on then off, the size and bytes of the MIDI file, and if there is an image,
// the format, size, and bytes of it; anything else is reserved, and 0

namespace {

constexpr size_t track_count_pos = 0x3A3;
constexpr uint8_t image_flag = 1 << 1;
constexpr int color_size = 3;
constexpr double zoom_scale = UNIT_TPS / static_cast<double>(ZOOM_TPS);
// display modes by the number they have in files
constexpr int saved_modes[] = {DISPLAY_BAR,     DISPLAY_LINE,    DISPLAY_PULSE, DISPLAY_BALL,
                               DISPLAY_FFT,     DISPLAY_VORONOI, DISPLAY_LOOP,  DISPLAY_ORBIT,
                               DISPLAY_TONNETZ, DISPLAY_STRINGS};

struct option_flag {
  OPTION option;
  int bit;
  char since = 'a';  // left alone by files from before this minor version
  bool inverted = false;
};

constexpr option_flag flags_10[] = {
    {OPTION::TRACK_DIVISION_LIVE, 7},
    {OPTION::TRACK_DIVISION_MIDI, 6},
    {OPTION::SET_HAND_RANGE, 5},
    {OPTION::SET_DARKEN_IMAGE, 4},
    {OPTION::SET_CIE_FUNCTION, 3},
    {OPTION::DYNAMIC_LABEL, 2},
    {OPTION::PARTICLE, 1},
    {OPTION::SCALE_VELOCITY, 0},
};
// bit 3 repeats quantization
constexpr option_flag flags_11[] = {
    {OPTION::SHADOW, 7},    {OPTION::NOW_LINE_USE_OVERLAY, 6}, {OPTION::USE_LEVEL_CONTROL, 5},
    {OPTION::LIMIT_FPS, 4}, {OPTION::SET_QUANTIZE, 2},         {OPTION::USE_LSTM, 1, 'd'},
};
constexpr option_flag flags_28[] = {
    {OPTION::FOLLOW_TEMPO_LIVE, 4, 'e', true},
    {OPTION::FOLLOW_TEMPO_MIDI, 3, 'e', true},
    {OPTION::BAR_GLOW, 7, 'e'},
    {OPTION::SMOOTH_EDGES, 6, 'e'},
    {OPTION::GPU_ENCODER, 5, 'e', true},
    {OPTION::GLOW, 2, 'f', true},
    {OPTION::SHOW_DYNAMICS, 1, 'f', true},
    {OPTION::SHOW_PEDAL, 0, 'f'},
};
constexpr option_flag flags_29[] = {
    {OPTION::SET_ORBIT_SIDES, 7, 'f'},
    {OPTION::TONNETZ_PATH, 4, 'f'},
    {OPTION::STRING_RESONANCE, 3, 'f'},
    {OPTION::USE_LEVELS, 1, 'f'},
};

template <size_t N>
void load_flags(const option_flag (&flags)[N], uint8_t byte, char version) {
  for (const option_flag& flag : flags) {
    if (version >= flag.since) {
      ctr.option.load(flag.option, ((byte >> flag.bit) & 1) != flag.inverted);
    }
  }
}

template <size_t N>
uint8_t pack_flags(const option_flag (&flags)[N]) {
  uint8_t byte = 0;
  for (const option_flag& flag : flags) {
    byte |= ((ctr.option.get(flag.option) != 0) != flag.inverted) << flag.bit;
  }
  return byte;
}

// only reads what the file has, and 0 past its end
class mki_reader {
 public:
  explicit mki_reader(const string& bytes) : bytes(bytes) {}

  template <class T>
  T read() {
    T value = {};
    if (sizeof(T) <= get_left()) {
      std::memcpy(&value, bytes.data() + pos, sizeof(T));
    }
    pos += sizeof(T);
    return value;
  }
  // 0 for infinities and nan, which release builds assume there are none of
  float read_float() {
    constexpr uint32_t exponent = 0xFFu << 23;
    const auto bits = read<uint32_t>();
    return (bits & exponent) == exponent ? 0 : std::bit_cast<float>(bits);
  }
  colorRGB read_color() {
    const auto [red, green, blue] = read<std::array<uint8_t, color_size>>();
    return {static_cast<double>(red), static_cast<double>(green), static_cast<double>(blue)};
  }
  void read_colors(vector<colorRGB>& colors) {
    for (colorRGB& col : colors) {
      col = read_color();
    }
  }
  string read_bytes(size_t count) {
    const string part = bytes.substr(std::min(pos, bytes.size()), count);
    pos += count;
    return part;
  }
  void move_to(size_t address) { pos = address; }
  void skip(size_t count) { pos += count; }
  size_t get_left() const { return bytes.size() - std::min(pos, bytes.size()); }

 private:
  const string& bytes;
  size_t pos = 0;
};

class mki_writer {
 public:
  template <class T>
  void write(const T& value) {
    bytes.append(reinterpret_cast<const char*>(&value), sizeof(T));
  }
  void write_color(const colorRGB& col) {
    for (const double part : {col.r, col.g, col.b}) {
      write(static_cast<uint8_t>(std::clamp(std::round(part), 0.0, 255.0)));
    }
  }
  void write_colors(const vector<colorRGB>& colors) {
    for (const colorRGB& col : colors) {
      write_color(col);
    }
  }
  void write_block(const string& block) {
    write(static_cast<uint32_t>(block.size()));
    bytes += block;
  }
  void fill_to(size_t address) { bytes.resize(address, 0); }
  const string& get_bytes() const { return bytes; }

 private:
  string bytes;
};

// finds the midi data in an mki file, false if any part of the file is missing
bool find_mki_midi(const string& bytes, string& midi_bytes) {
  constexpr uint32_t max_track_colors = 1 << 15;
  if (bytes.size() < track_count_pos + sizeof(uint32_t)) {
    return false;
  }

  mki_reader reader(bytes);
  reader.move_to(track_count_pos);
  const auto track_colors = reader.read<uint32_t>();
  if (track_colors > max_track_colors) {
    return false;
  }
  reader.skip(2 * color_size * track_colors);
  if (reader.get_left() < sizeof(uint32_t)) {
    return false;
  }
  const auto midi_size = reader.read<uint32_t>();
  if (midi_size > reader.get_left()) {
    return false;
  }
  midi_bytes = reader.read_bytes(midi_size);

  if (bytes[1] & image_flag) {
    if (reader.get_left() < 2 * sizeof(uint32_t)) {
      return false;
    }
    reader.skip(sizeof(uint32_t));
    return reader.read<uint32_t>() <= reader.get_left();
  }
  return true;
}

}  // namespace

fileType controller::load(const string& path, view_settings& settings, bool keep_look) {
  auto start = std::chrono::high_resolution_clock::now();
  const fileType type = getExtension(path) == "mki" ? FILE_MKI : FILE_MIDI;

  string bytes;
  if (isValidPath(path, PATH_DATA)) {
    bytes = read_file(path);
  }

  // the open file stays as it is unless all of the new one can be read
  string midi_bytes;
  MidiFile midifile;
  if (type == FILE_MIDI) {
    midi_bytes = bytes;
  }
  if ((type == FILE_MKI && !find_mki_midi(bytes, midi_bytes)) || midi_bytes.empty() ||
      !read_midi(midi_bytes, midifile)) {
    show_error("unable to open " + path);
    return FILE_NONE;
  }

  // a file is laid out as one even during live play
  const bool live = leave_live_view();
  midiData = midi_bytes;

  if (type == FILE_MKI && !keep_look) {
    logW(LL_INFO, "load MKI:", path);
    read_mki(bytes, midifile, settings);
  }
  else {
    logW(LL_INFO, "load MIDI:", path);

    file.load(midifile);

    if (keep_look) {
      fill_track_colors();
    }
    else {
      reset_colors();
    }
  }
  return_to_live_view(live);

  fType = type;
  fPath = path;
  fileOutput.load(file.message);
  reset_views();
  particle.clear();

  debug_time(start, "load");
  return type;
}

void controller::read_mki(const string& bytes, MidiFile& midifile, view_settings& settings) {
  mki_reader reader(bytes);
  const auto read_byte = [&]() { return reader.read<uint8_t>(); };
  const auto is_set = [](uint8_t byte, int bit) { return ((byte >> bit) & 1) != 0; };

  const uint8_t version = read_byte();
  const char minor = 'a' - 1 + (version & 0xF);
  logW(LL_INFO, "MKI v" + to_string(version >> 4) + minor);

  const uint8_t shown = read_byte();
  settings.now_line = is_set(shown, 7);
  settings.show_fps = is_set(shown, 6);
  settings.show_image = is_set(shown, 5);
  renderSheet = is_set(shown, 4);
  settings.measure_line = is_set(shown, 3);
  settings.measure_number = is_set(shown, 2);
  const bool has_image = (shown & image_flag) != 0;
  settings.show_key = is_set(shown, 0);

  const uint8_t shown_too = read_byte();
  settings.show_tempo = is_set(shown_too, 7);
  const int layout = minor >= 'f' ? (shown_too >> 5) & 0b11 : 0;
  settings.orientation = layout == 1 || layout == 2 ? ORIENT_FALLING : ORIENT_HORIZONTAL;
  settings.show_piano = layout >= 2;
  settings.show_overview = minor >= 'f' && is_set(shown_too, 4);

  reader.move_to(0x0A);
  const uint8_t modes = read_byte();
  settings.color_mode = modes >> 4;
  if (settings.color_mode > COLOR_TONIC) {
    settings.color_mode = COLOR_PART;
  }
  const unsigned int saved_mode = modes & 0xF;
  settings.display_mode = saved_mode < std::size(saved_modes) ? saved_modes[saved_mode] : DISPLAY_BAR;
  const uint8_t song_time = read_byte();
  settings.song_time_type = std::min<int>(song_time >> 4, SONGTIME_NONE);
  settings.tonic_offset = (song_time & 0xF) % TONIC_COUNT;
  image_placement placement = {};
  placement.window.x = reader.read<uint16_t>();
  placement.window.y = reader.read<uint16_t>();
  update_bars();
  placement.top = barHeight;
  if (placement.window.x == 0 || placement.window.y <= placement.top) {
    placement.window = {W_WIDTH, W_HEIGHT};
  }

  reader.move_to(0x10);
  load_flags(flags_10, read_byte(), minor);
  image_darken = -1;
  load_flags(flags_11, read_byte(), minor);
  if (!input.lstm_enabled()) {
    option.load(OPTION::USE_LSTM, false);
  }

  const uint8_t hand_range = read_byte();
  option.load(OPTION::HAND_RANGE, hand_range >> 2);
  option.load(OPTION::CIE_FUNCTION, hand_range & 0b11);
  option.load(OPTION::DARKEN_IMAGE, read_byte());
  option.load(OPTION::LEVEL_CONTROL_R, read_byte());
  option.load(OPTION::LEVEL_CONTROL_G, read_byte());
  option.load(OPTION::LEVEL_CONTROL_B, read_byte());
  option.load(OPTION::SHADOW_ANGLE, reader.read<uint16_t>());
  const uint8_t shadow_distance = read_byte();
  option.load(OPTION::SHADOW_DISTANCE, shadow_distance >> 2);
  option.load(OPTION::QUANTIZE_LIVE, 1 << (shadow_distance & 0b11));
  option.load(OPTION::QUANTIZE_MIDI, 1 << (read_byte() & 0b11));

  if (minor >= 'd') {
    bgNow = reader.read_color();
    bgMeasure = reader.read_color();
    bgSheet = reader.read_color();
    const auto ratio = reader.read_float();
    if (ratio > 0 && ratio < 1) {
      settings.now_line_x = clampValue<double>(ratio * getWidth(), 1, getWidth() - 1);
    }
  }

  reader.move_to(0x28);
  load_flags(flags_28, read_byte(), minor);
  const uint8_t mode_options = read_byte();
  load_flags(flags_29, mode_options, minor);
  bg_picked = minor >= 'f' && is_set(mode_options, 2);
  if (minor >= 'f') {
    option.load(OPTION::ORBIT_SIDES, 1 + ((mode_options >> 5) & 0b11));
    bgSheetNote = reader.read_color();
    const uint8_t orbit_turn = read_byte();
    if (orbit_turn != 0) {
      option.load(OPTION::SET_ORBIT_TURN, is_set(orbit_turn, 7));
      option.load(OPTION::ORBIT_TURN, std::clamp(orbit_turn & 0b11111, MIN_ORBIT_TURN, MAX_ORBIT_TURN));
    }
  }

  const auto read_zoom = [&](double& zoom) {
    constexpr float max_zoom = 1000;
    const auto saved = reader.read_float();
    if (saved > 0 && saved < max_zoom) {
      zoom = saved / zoom_scale;
      return true;
    }
    return false;
  };
  reader.move_to(0x30);
  const bool has_voronoi_zoom = read_zoom(settings.voronoi_zoom);
  const auto fall_now = reader.read_float();
  if (fall_now > 0 && fall_now < 1) {
    settings.fall_now = fall_now;
  }
  option.reset_levels();
  const int black = read_byte();
  const int white = read_byte();
  const auto gamma = reader.read<uint16_t>();
  const int out_black = read_byte();
  const int out_white = read_byte();
  if (minor >= 'f' && gamma != 0) {
    option.load(OPTION::LEVEL_BLACK, black - read_byte());
    option.load(OPTION::LEVEL_WHITE, white);
    option.load(OPTION::LEVEL_GAMMA, std::clamp<int>(gamma, MIN_GAMMA, MAX_GAMMA));
    option.load(OPTION::LEVEL_OUT_BLACK, out_black - read_byte());
    option.load(OPTION::LEVEL_OUT_WHITE, out_white);
  }
  reader.move_to(0x40);
  if (read_zoom(settings.note_zoom) && !has_voronoi_zoom && settings.display_mode == DISPLAY_VORONOI) {
    settings.voronoi_zoom = settings.note_zoom;
  }

  placement.position.x = reader.read<int16_t>();
  placement.position.y = reader.read<int16_t>();
  placement.scale = reader.read_float();
  placement.default_scale = reader.read_float();

  reader.move_to(0x58);
  for (auto* colors : {&setTonicOn, &setTonicOff, &setVelocityOn, &setVelocityOff}) {
    reader.read_colors(*colors);
  }
  bgColor = reader.read_color();
  const auto track_count = reader.read<uint32_t>();
  for (auto* colors : {&setTrackOn, &setTrackOff}) {
    colors->resize(track_count);
    reader.read_colors(*colors);
  }

  // already taken out of the file
  reader.skip(reader.read<uint32_t>());
  file.load(midifile);
  fill_track_colors();

  // images belong to the file
  image.unloadData();
  if (has_image) {
    const auto format = reader.read<int32_t>();
    const auto size = reader.read<uint32_t>();
    image.start_load(reader.read_bytes(size), format, placement);
  }

  // update background-dependent values
  optimizeBGColor();
}

bool controller::save(const string& path, const view_settings& settings) {
  image.finish_load();

  mki_writer writer;
  writer.write<uint8_t>((MKI_VER_MAJOR & 0xF) << 4 | (MKI_VER_MINOR & 0xF));
  writer.write<uint8_t>(settings.now_line << 7 | settings.show_fps << 6 | settings.show_image << 5 |
                        renderSheet << 4 | settings.measure_line << 3 | settings.measure_number << 2 |
                        (image.exists() ? image_flag : 0) | settings.show_key);
  const int layout =
      settings.orientation == ORIENT_FALLING ? 1 + settings.show_piano : 3 * settings.show_piano;
  writer.write<uint8_t>(settings.show_tempo << 7 | layout << 5 | settings.show_overview << 4);

  writer.fill_to(0x0A);
  const int saved_mode = std::ranges::find(saved_modes, settings.display_mode) - std::begin(saved_modes);
  writer.write<uint8_t>(settings.color_mode << 4 | saved_mode);
  writer.write<uint8_t>(settings.song_time_type << 4 | settings.tonic_offset);
  const image_placement& placed = image.placed;
  if (image.exists()) {
    writer.write<uint16_t>(placed.window.x);
    writer.write<uint16_t>(placed.window.y);
  }

  writer.fill_to(0x10);
  writer.write(pack_flags(flags_10));
  writer.write<uint8_t>(pack_flags(flags_11) | (option.get(OPTION::SET_QUANTIZE) != 0) << 3);
  writer.write<uint8_t>(option.get(OPTION::HAND_RANGE) << 2 | option.get(OPTION::CIE_FUNCTION));
  writer.write<uint8_t>(option.get(OPTION::DARKEN_IMAGE));
  writer.write<uint8_t>(option.get(OPTION::LEVEL_CONTROL_R));
  writer.write<uint8_t>(option.get(OPTION::LEVEL_CONTROL_G));
  writer.write<uint8_t>(option.get(OPTION::LEVEL_CONTROL_B));
  writer.write<uint16_t>(option.get(OPTION::SHADOW_ANGLE));
  const auto find_power = [&](OPTION quantize) {
    return std::countr_zero(static_cast<unsigned int>(option.get(quantize))) & 0b11;
  };
  writer.write<uint8_t>(option.get(OPTION::SHADOW_DISTANCE) << 2 | find_power(OPTION::QUANTIZE_LIVE));
  writer.write<uint8_t>(find_power(OPTION::QUANTIZE_MIDI));
  writer.write_color(bgNow);
  writer.write_color(bgMeasure);
  writer.write_color(bgSheet);
  writer.write<float>(settings.now_line_x / getWidth());
  writer.write(pack_flags(flags_28));
  writer.write<uint8_t>(pack_flags(flags_29) | ((option.get(OPTION::ORBIT_SIDES) - 1) & 0b11) << 5 |
                        bg_picked << 2);
  writer.write_color(bgSheetNote);
  writer.write<uint8_t>((option.get(OPTION::SET_ORBIT_TURN) != 0) << 7 | option.get(OPTION::ORBIT_TURN));

  writer.fill_to(0x30);
  writer.write<float>(settings.voronoi_zoom * zoom_scale);
  writer.write<float>(settings.fall_now);
  const int black = option.get(OPTION::LEVEL_BLACK);
  const int out_black = option.get(OPTION::LEVEL_OUT_BLACK);
  writer.write<uint8_t>(std::max(black, 0));
  writer.write<uint8_t>(option.get(OPTION::LEVEL_WHITE));
  writer.write<uint16_t>(option.get(OPTION::LEVEL_GAMMA));
  writer.write<uint8_t>(std::max(out_black, 0));
  writer.write<uint8_t>(option.get(OPTION::LEVEL_OUT_WHITE));
  writer.write<uint8_t>(std::max(-black, 0));
  writer.write<uint8_t>(std::max(-out_black, 0));
  writer.fill_to(0x40);
  writer.write<float>(settings.note_zoom * zoom_scale);

  if (image.exists()) {
    // an image can reach further than what is saved
    for (const float place : {placed.position.x, placed.position.y}) {
      writer.write<int16_t>(std::clamp<float>(std::round(place), INT16_MIN, INT16_MAX));
    }
    writer.write<float>(placed.scale);
    writer.write<float>(placed.default_scale);
    writer.write<float>(image.meanV);
    writer.write(image.numColors);
  }
  writer.fill_to(0x58);

  for (const auto* colors : {&setTonicOn, &setTonicOff, &setVelocityOn, &setVelocityOff}) {
    writer.write_colors(*colors);
  }
  writer.write_color(bgColor);
  writer.write<uint32_t>(setTrackOn.size());
  writer.write_colors(setTrackOn);
  writer.write_colors(setTrackOff);
  writer.write_block(midiData);
  if (image.exists()) {
    writer.write<int32_t>(image.format);
    writer.write_block(image.file_bytes);
  }

  if (!replace_file(path, writer.get_bytes())) {
    show_error("unable to save " + path);
    return false;
  }
  fType = FILE_MKI;
  fPath = path;
  info.reset();
  logW(LL_INFO, "save MKI:", path);
  return true;
}
