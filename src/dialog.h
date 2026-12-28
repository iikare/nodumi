#pragma once

#include <string>
#include <unordered_map>

#include "aghdef.h"
#include "box.h"
#include "dia_opt.h"
#include "enum.h"
#include "log.h"
#include "scene.h"

using std::string;
using std::unordered_map;

class dialogController {
 public:
  void init();

  void render(const note_scene& scene);

  void process();
  // whether the pointer is on something that can be clicked
  bool on_control() const;
  void end_process();
  // on a row of boxes for pages or display modes, scrolling down goes to the next box
  void scroll(float wheel);
  // whether the dialog shown has pages
  bool has_pages() const { return get_status(DIALOG::PREFERENCES) || get_status(DIALOG::FILE); }
  // shows a page of the open dialog, counted from 1
  void show_page(int page);
  // picks the display mode whose options PREF::P4 shows
  void show_mode(int mode);
  // shows the options that belong to the display mode in use
  void follow_mode(int mode);
  // drawn while files are dragged over the window
  void render_drop();

  bool hover();

  bool get_status(DIALOG d) const;
  bool is_shown() const;
  void set_status(DIALOG d, bool value);
  void clear_status();
  // closes any dialog, and lets go of a slider being dragged
  void close();
  void clear_invert_status(DIALOG d);

  PREF c_pref_t = PREF::P1;

 private:
  // -1 if there is none
  int find_hovered_tab() const;
  // DISPLAY_NONE if there is none
  int find_hovered_mode() const;
  // of the page and mode shown
  vector<dialogOption>& get_options();
  const vector<dialogOption>& get_options() const;
  // on PREF::P4, the first row has a box for each mode
  int get_first_row() const { return c_pref_t == PREF::P4 ? 1 : 0; }
  rect get_area(DIALOG d) const;
  // the pages of the open dialog
  int get_page() const;
  int get_page_count() const;
  string get_title() const;
  rect get_tab_box(int tab) const;
  // title, box for each page, and name of the page shown; returns where the name ends
  int render_tabs(const string& label) const;
  rect get_mode_box(int mode) const;
  void render_modes() const;

  unordered_map<PREF, vector<dialogOption>> dia_opts;
  // by display mode
  vector<vector<dialogOption>> mode_opts;
  int shown_mode = 0;
  FILE_PAGE file_page = FILE_PAGE::FILE;
  // part of a notch scrolled so far, as touchpads do
  float wheel_rest = 0;
  unordered_map<PREF, string> dia_menu_label = {
      {PREF::P1, "PREF_P1"},
      {PREF::P2, "PREF_P2"},
      {PREF::P3, "PREF_P3"},
      {PREF::P4, "PREF_P4"},
  };

  vector<bool> dialog_status = {};

  void renderPreference();
  void render_file(const note_scene& scene);
  void renderInfo();

  int getItemX(int pos) const;
  int getItemY(int pos) const;

  static constexpr int iconTextSize = 30;
  static constexpr int iconTextAdjust = 10;
  static constexpr double borderMargin = 20;
  static constexpr double iconScale = 0.3;
  const string copySym = "©";
  const string copy = " iika-re 2020-" + string(COPY_YEAR);

  static constexpr int copySymSize = 22;

  static constexpr int prefItemXSpacing = 30;
  static constexpr int prefItemYSpacing = 28;
  static constexpr int prefLabelSize = 25;
  static constexpr int itemRectSize = 24;
  static constexpr int itemRectInnerSize = 12;
  static constexpr int itemFontSize = 18;
  static constexpr int mode_box_size = 18;
  static constexpr int mode_box_inner_size = 8;
  static constexpr int mode_box_spacing = 4;

  static constexpr int optBottomMargin = 10;

  static constexpr int drop_width = 460;
  static constexpr int drop_height = 230;
};
