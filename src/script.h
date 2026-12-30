#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "box.h"
#include "color.h"
#include "enum.h"
#include "view_settings.h"

using std::string;
using std::vector;

struct script_value {
  // paths are complete
  string text;
  vector<double> numbers;
  vector<colorRGB> colors;
  bool is_off = false;
};

// settings from the command line and from script files, for the first song opened
class script_mode {
 public:
  enum class outcome { RUN, EXIT, FAIL };

  // also prints help, and what is wrong with the arguments
  outcome read(int argc, char* argv[]);

  // with the menu bar
  point get_window_size() const;
  bool has_video() const { return find("video") != nullptr; }
  // whether the song is shown with the settings of another file
  bool keeps_look() const { return waiting && preset_loaded; }
  // until finish
  bool is_waiting() const { return waiting; }

  // for before the first frame, which opens the song
  void open_files(view_settings& settings);
  // for when the song is open, opens the image
  void set_view(view_settings& settings);
  // for when the image is open, starts playback or the video; returns what else to do
  ACTION finish(view_settings& settings);

 private:
  using value_map = std::map<string, script_value, std::less<>>;

  // these return false after printing what is wrong
  bool read_script(const string& path);
  static bool add(value_map& values, const string& name, const string& text, const string& where,
                  const string& folder);
  bool check() const;

  const script_value* find(const string& name) const;
  bool is_on(const string& name) const;
  // the first number of a setting, or the default
  double find_number(const string& name, double other) const;
  // in time units, empty for a measure the song doesn't have
  std::optional<double> find_time(const string& name, double other) const;

  // returns whether options of the program changed
  bool apply(view_settings& settings) const;
  void place_image() const;
  void set_colors(const view_settings& settings) const;
  void open_ports() const;
  void start_video() const;

  value_map values;
  bool waiting = true;
  bool preset_loaded = false;
};
