#pragma once

#include <functional>
#include <limits>
#include <random>
#include <sstream>
#include <stack>
#include <unordered_map>
#include <vector>

#include "asset.h"
#include "buffer.h"
#include "build_target.h"
#include "color.h"
#include "colorgen.h"
#include "data.h"
#include "dialog.h"
#include "fft.h"
#include "file_info.h"
#include "font.h"
#include "gfx.h"
#include "glow.h"
#include "image.h"
#include "input.h"
#include "io.h"
#include "menuctr.h"
#include "midi.h"
#include "misc.h"
#include "option.h"
#include "orbit.h"
#include "output.h"
#include "output_sync.h"
#include "overview.h"
#include "particle.h"
#include "shader.h"
#include "text.h"
#include "tonnetz.h"
#include "video.h"
#include "view_settings.h"
#include "voronoi.h"
#include "warning.h"
#include "window.h"

using std::stack;
using std::stringstream;
using std::unordered_map;
using std::vector;

class menuController;
class voronoiController;

// part of the song shown in a video
struct video_range {
  double start = 0;
  // the last time of the song at most
  double end = std::numeric_limits<double>::max();
  int fps = video_export::default_fps;
};

class controller {
 public:
  controller();

  // returns false without a window to draw in
  // a hidden window is for videos only
  bool init(vector<asset>& assetSet, const point& size, bool hidden);
  void unloadData();
  void setCloseFlag();
  // for after sheet music is shown or hidden
  void update_bars();

  font_face& getFont(const string& id, int size);
  texture& getImage(const string& imageIdentifier);
  pair<unsigned char*, unsigned int>& getModel(const string& modelIdentifier);

  void beginFrame();
  void endFrame();

  void beginShaderMode(const string& shaderIdentifier) {
    gfx.begin_shader(getShaderData(shaderIdentifier).get_program());
  }
  void endShaderMode() { gfx.end_shader(); }

  void pushTextureMode(string rtex_id, render_target* rtex_ptr);
  void popTextureMode();

  shaderData& getShaderData(const string& shaderIdentifier);
  template <class T>
  void setShaderValue(const string& shader, const string& uf, const T& val) {
    shaderData& data = getShaderData(shader);
    gfx.flush_shader(data.get_program());
    data.setShaderValue(uf, val);
  }

  void setShaderTexture(const string& shader, const string& uf, const texture& tex) {
    shaderData& data = getShaderData(shader);
    gfx.flush_shader(data.get_program());
    data.setShaderTexture(uf, tex);
  }

  const render_target& getFrameBuffer() { return framebuffer; }
  void updateFrameBuffer();

  void toggleLivePlay();
  void criticalSection(bool enter);

  // how many tracks the current mode needs colors for
  int count_track_colors();
  void reset_track_colors();
  void reset_colors();
  // item of the color scheme menu that made the colors, or -1 once they are changed
  int find_palette();
  bool has_default_tracks();
  // makes every color set from the image, to be readable on what notes are drawn over
  // each seed gives other colors
  void color_from_image(const view_settings& settings, unsigned int seed = std::random_device{}());
  // brings back an image that color_from_image darkened
  void undo_image_darken();
  // redoes the split between hands of a file with a single track
  void divide_tracks();
  void reload_file();

  // shown in a message box, which stops playback, or ends the program if it is unattended
  void show_error(const string& message);
  // adds an extension to a path from a save dialog, empty if that names a file which should be kept
  string add_extension(const string& path, const string& extension);

  void update(double& nowLineX);
  void updateFiles(const string& path);
  ACTION process(ACTION action);

  // plays the song into a video file, with input locked
  bool start_video(const string& path, const video_range& range = {});

  void optimizeBGColor();
  // background of voronoi cells, light unless a black background is picked
  colorRGB get_cell_color() const;
  // how much effects should add light rather than cover the background, from 0 to 1
  double find_glow(const colorRGB& background) const;
  vector<colorRGB>& findColorSet(int colorMode, bool on);

  vector<string> generateMenuLabels(const menuContentType& contentType);

  void clear();
  void rebuild_sheet();
  // the type of file loaded, or none if it can't be read, which leaves the open file in place
  // keep_look opens only the notes of an MKI file, and keeps the colors
  fileType load(const string& path, view_settings& settings, bool keep_look = false);
  // the old file is kept if this fails
  bool save(const string& path, const view_settings& settings);

  bool getProgramState() const { return programState; }
  bool getLiveState() const { return livePlayState; }
  bool is_dialog_open() const {
    return open_file.is_open() || open_image.is_open() || save_file.is_open() || save_video.is_open();
  }
  // playback is held while a file dialog is open, and goes on once it closes
  bool is_playing() const { return run && !is_dialog_open(); }
  fileType getFileType() const;
  string getFilePath() const;
  string getFileFullPath() const;
  // bytes of midi data in the file
  const string& get_midi() const { return midiData; }
  double getPauseTime() const { return pauseTime; }

  midi& getStream();
  vector<note>& getNotes();
  int getTrackCount();
  int getNoteCount();
  double getLastTime();
  int getTempo(double offset) const;
  int getCurrentMeasure() const;
  int getMeasureCount() const;
  string getKeySigLabel(double offset) const;
  string getTempoLabel(double offset) const;
  keySig find_key_sig(double offset) const;
  string getNoteLabel(int index);

  int getWidth() const { return window.get_width(); }
  int getHeight() const { return window.get_height(); }
  point getSize() const { return {getWidth(), getHeight()}; }
  int getMouseX() const { return getMousePosition().x; };
  int getMouseY() const { return getMousePosition().y; };

  void setWidth(int w) { window.set_size(w, getHeight()); }
  void setHeight(int h) { window.set_size(getWidth(), h); }

  int findCurrentMeasure(double pos) const;

  window_controller window;
  gfx_controller gfx;
  glyph_atlas atlas;
  video_export video;

  midi file;
  midiInput input;
  midiOutput output;
  string midiData;

  textController text;
  imageController image;
  menuController menu;
  dialogController dialog;
  optionController option;
  ioController open_file = ioController(SDL_FILEDIALOG_OPENFILE, FILTER_FILE_NAME, FILTER_FILE);
  ioController open_image = ioController(SDL_FILEDIALOG_OPENFILE, FILTER_IMAGE_NAME, FILTER_IMAGE);
  ioController save_file = ioController(SDL_FILEDIALOG_SAVEFILE, FILTER_SAVE_NAME, FILTER_SAVE);
  ioController save_video = ioController(SDL_FILEDIALOG_SAVEFILE, FILTER_VIDEO_NAME, FILTER_VIDEO);
  warningController warning;
  bufferController buffer;

  particleController particle;
  glowController glow;
  voronoiController voronoi;
  fftController fft;
  orbit_mode orbit;
  tonnetz_mode tonnetz;
  overview_strip overview;
  file_info info;

  // the notes alone, for effects that need their outline
  render_target note_layer;

  // the page of sheet music shown, which only changes with the page
  render_target sheet_layer;

  // what is under the now line, for its overlay blend
  texture now_line_under;
  texture now_row_under;
  // what is under the measure lines and numbers of DISPLAY_VORONOI
  texture cells_under;

  bool run = false;
  // closes after a video or an error, without asking anything
  bool unattended = false;
  bool has_failed = false;

  double timeOffset = 0;

  vector<colorRGB> setTrackOn;
  vector<colorRGB> setTrackOff;
  vector<colorRGB> setVelocityOn;
  vector<colorRGB> setVelocityOff;
  vector<colorRGB> setTonicOn;
  vector<colorRGB> setTonicOff;

  colorRGB bgDark = colorRGB(0, 0, 0);
  colorRGB bgLight = colorRGB(255, 255, 255);
  colorRGB bgNow = colorRGB(255, 0, 0);
  colorRGB bgColor = bgDark;
  colorRGB bgColor2 = bgLight;
  bool bg_picked = false;
  colorRGB bgMenu = colorRGB(222, 222, 222);
  colorRGB bgMenuShade = colorRGB(155, 155, 155);
  colorRGB bgMenuOff = colorRGB(186, 186, 186);
  colorRGB bgMenuOffText = colorRGB(98, 98, 98);
  colorRGB bgMenuLine = colorRGB(22, 22, 22);
  colorRGB bgSheet = colorRGB(255, 252, 242);
  colorRGB bgSheetNote = colorRGB(0, 0, 0);
  colorRGB bgMeasure = colorRGB(155, 155, 155);
  colorRGB bgIcon = colorRGB(34, 115, 150);
  colorRGB bgOpt = colorRGB(215, 38, 61);
  colorRGB bgOpt2 = colorRGB(56, 145, 166);

  static constexpr int menuHeight = 20;
  static constexpr int sheetHeight = 250;
  int barHeight = 0;
  int topHeight = 0;

  static constexpr int barWidth = 10;
  static constexpr int barSpacing = 100;
  static constexpr int barMargin = (menuHeight + sheetHeight - barSpacing - 4 * barWidth) / 2 - 1;

  static constexpr int sheetSideMargin = 30;
  static constexpr int sheetSymbolWidth = sheetSideMargin + 42;

  static constexpr int prefWidth = 500;
  static constexpr int prefHeight = 282;

  static constexpr int fileWidth = 660;
  static constexpr int fileHeight = 400;

  static constexpr int infoWidth = 500;
  static constexpr int infoHeight = 254;

  // shared across load/save routines

  // sheet music is shown by default, with or without a file
  bool renderSheet = true;
  double livePlayOffset;
  int curMeasure;
  int pendingActionValue;
  string pendingColorValue;
  double pending_zoom = 0;

 private:
  void initData(const vector<asset>& assetSet);

  void updateKeyState();
  void updateDimension(double& nowLineX);
  void updateDroppedFiles();

  void updateResolution();

  void read_mki(const string& bytes, MidiFile& midifile, view_settings& settings);
  // adds default colors for tracks that have none
  void fill_track_colors();
  vector<colorRGB> join_color_sets() const;
  // makes the open file the current one for a moment, returns whether live play was on
  bool leave_live_view();
  void return_to_live_view(bool live);

  void update_video();
  void stop_video();
  void show_video_progress();
  // the same as in SH_LEVEL, aside from darkening
  colorRGB apply_levels(colorRGB col);
  // undoes the dimming of colors by the levels, which would leave hardly any hue
  void stretch_levels(vector<colorRGB>& colors);
  // for each channel, 1 without level control
  colorRGB get_channel_levels();
  // for when the notes change, forgets what was worked out from them
  void reset_views();
  // fits everything drawn into to the size of the window
  void resize_view();
  void update_idle();

  // of the video being exported
  video_range recorded;
  int shown_percent = 0;

  render_target framebuffer;
  stack<pair<string, pair<render_target*, int>>> renderStack;

  int lastWidth = 0;

  // measures to move this frame while Shift and an arrow key are held
  int count_measure_steps(bool left);
  // seconds held, negative if not
  double measure_hold = -1;
  bool measure_hold_left = false;
  double measure_carry = 0;

  // track colors of whichever of live play and the open file is off
  static constexpr int live_track_count = 2;
  // darken level color_from_image chose, or -1
  int image_darken = -1;
  // every color set as color_from_image made them
  vector<colorRGB> image_colors;
  vector<colorRGB> other_track_on;
  vector<colorRGB> other_track_off;

  bool programState = true;
  bool livePlayState;
  bool sheet_stale = false;  // the file's sheet missed a layout change made while playing live
  fileType fType = FILE_NONE;
  string fPath;

  double runTime;
  double pauseTime;

  vector<note>* notes;

  outputInstance fileOutput;

  unordered_map<string, pair<asset, map<int, font_face>>> fontMap;
  unordered_map<string, texture> imageMap;
  unordered_map<string, shaderData> shaderMap;
  unordered_map<string, pair<unsigned char*, unsigned int>> modelMap;
};
