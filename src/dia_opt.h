#pragma once

#include <string>
#include <type_traits>
#include <vector>

#include "enum.h"
#include "log.h"

using std::string;
using std::vector;

class dialogOption {
 public:
  dialogOption() = delete;

  // basic check box
  dialogOption(DIA_OPT t, OPTION opt_t, const vector<string>& label);

  // check box with a row of subboxes per suboption, labels past the first go right of the rows
  dialogOption(DIA_OPT t, OPTION opt_t, const vector<OPTION>& sub_opts_t, const vector<string>& label,
               const vector<string>& val, const vector<int>& res);

  // multiple sliders (implicitly slider w/one parent condition), labels past the first go above them
  dialogOption(OPTION opt_t, vector<OPTION> sub_opts_t, const vector<string>& label,
               const vector<pair<string, string>>& val, const vector<pair<int, int>>& res);

  // turns a check box into that of another option
  void set_option(OPTION opt_t) { link_opt = opt_t; }
  OPTION get_option() const { return link_opt; }

  void render(int in_x, int in_y);

  int get_height();

  void process();
  bool is_hovered() const;
  void end_process();

 private:
  void renderBox();
  void renderSlider();

  void updateSliderValue(int index = -1);
  bool has_slider_labels() const { return text.size() > link_sub_opt_set.size(); }
  int get_slider_spacing() const {
    return has_slider_labels() ? slider_label_spacing : sliderVerticalSpacing;
  }
  // where the line of a slider is
  int get_slider_y(int index) const;

  // the label counts as part of the box
  bool on_check_box() const;
  // index of the subbox, counted row by row, or slider under the pointer, -1 if none
  int find_hovered_item() const;

  DIA_OPT type;
  OPTION link_opt;
  vector<OPTION> link_sub_opt_set;

  bool sliderActive = false;
  int sliderIndex = -1;

  int x = 0;
  int y = 0;

  vector<string> text;
  vector<string> value;
  vector<int> result;

  vector<pair<string, string>> value_set;
  vector<pair<int, int>> result_set;

  static constexpr int itemRectSize = 24;
  static constexpr int itemRectInnerSize = 12;
  static constexpr int itemFontSize = 18;

  static constexpr int labelOffset = itemRectSize + 4;
  static constexpr int boxOffset = itemRectSize + 4;
  static constexpr int boxW = 30;
  static constexpr int boxH = 30;
  static constexpr int boxSpacing = 5;
  static constexpr int boxRowSpacing = 4;

  static constexpr int sliderLineSize = 180;
  static constexpr int sliderLineDashSize = 4;
  static constexpr int sliderBoxSize = 12;
  static constexpr int sliderVerticalSpacing = 20;
  static constexpr int slider_label_spacing = 36;
  static constexpr int slider_label_size = 15;
};
