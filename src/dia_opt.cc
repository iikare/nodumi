#include "dia_opt.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "box.h"
#include "build_target.h"
#include "define.h"
#include "wrap.h"

namespace {

// from 0 to 1; gamma is on a logarithmic scale, with no change in the middle
double find_slider_ratio(OPTION opt, int low, int high) {
  const double value = ctr.option.get(opt);
  if (opt == OPTION::LEVEL_GAMMA) {
    return std::log(value / low) / std::log(static_cast<double>(high) / low);
  }
  return (value - low) / (high - low);
}

}  // namespace

dialogOption::dialogOption(DIA_OPT t, OPTION opt_t, const vector<string>& label) {
  if (t != DIA_OPT::CHECK_ONLY) {
    logW(LL_CRIT, "invalid constructor for dialog option of type", t, "- expecting type",
         DIA_OPT::CHECK_ONLY);
    return;
  }
  type = t;
  link_opt = opt_t;
  text = label;
  x = y = 0;

  if (label.size() < 1) {
    logW(LL_CRIT, "dialog option of type", t, "has invalid label set");
  }
}

dialogOption::dialogOption(DIA_OPT t, OPTION opt_t, const vector<OPTION>& sub_opts_t,
                           const vector<string>& label, const vector<string>& val, const vector<int>& res) {
  if (t != DIA_OPT::SUBBOX) {
    logW(LL_CRIT, "invalid constructor for dialog option of type", t, "- expecting", DIA_OPT::SUBBOX);
    return;
  }

  if (label.size() < 1) {
    logW(LL_CRIT, "dialog option of type", type, "has invalid label set");
    return;
  }

  if (val.size() != res.size()) {
    logW(LL_CRIT, "inconsistent option result size:", val.size(), "v.", res.size());
  }

  type = t;
  link_opt = opt_t;
  link_sub_opt_set = sub_opts_t;
  text = label;
  value = val;
  result = res;
  x = y = 0;
}

// multiple sliders (implicitly slider)
dialogOption::dialogOption(OPTION opt_t, vector<OPTION> sub_opts_t, const vector<string>& label,
                           const vector<pair<string, string>>& val, const vector<pair<int, int>>& res) {
  if (label.size() < 1) {
    logW(LL_CRIT, "dialog option of type", type, "has invalid label set");
    return;
  }

  if (val.size() != res.size()) {
    logW(LL_CRIT, "inconsistent option result size:", val.size(), "v.", res.size());
  }
  type = DIA_OPT::SLIDER;
  x = y = 0;
  text = label;
  link_opt = opt_t;
  link_sub_opt_set = sub_opts_t;
  value_set = val;
  result_set = res;
}

int dialogOption::get_slider_y(int index) const {
  return y + boxOffset + 10 + (has_slider_labels() ? slider_label_size : 0) + index * get_slider_spacing();
}

bool dialogOption::on_check_box() const {
  const int label_width = measureTextEx(text[0], itemFontSize).x;
  return pointInBox(getMousePosition(), {x, y, labelOffset + label_width, itemRectSize});
}

int dialogOption::find_hovered_item() const {
  if (!ctr.option.get(link_opt)) {
    return -1;
  }
  const int x_start = x + boxOffset;
  const int y_start = y + boxOffset;

  if (type == DIA_OPT::SUBBOX) {
    for (unsigned int row = 0; row < link_sub_opt_set.size(); ++row) {
      const int box_y = y_start + row * (boxH + boxRowSpacing);
      for (unsigned int v = 0; v < value.size(); ++v) {
        const int box_x = x_start + v * (boxW + boxSpacing);
        if (pointInBox(getMousePosition(), {box_x, box_y, boxW, boxH})) {
          return row * value.size() + v;
        }
      }
    }
  }
  else if (type == DIA_OPT::SLIDER) {
    constexpr int margin = sliderBoxSize / 2;
    for (unsigned int i = 0; i < result_set.size(); ++i) {
      const int slider_y = get_slider_y(i) - margin;
      if (pointInBox(getMousePosition(),
                     {x_start - margin, slider_y, sliderLineSize + 2 * margin, 2 * margin})) {
        return i;
      }
    }
  }
  return -1;
}

bool dialogOption::is_hovered() const {
  return !ctr.option.invalid(link_opt) && (sliderActive || on_check_box() || find_hovered_item() != -1);
}

void dialogOption::process() {
  if (ctr.option.invalid(link_opt)) {
    return;
  }
  if (on_check_box()) {
    ctr.option.invert(link_opt);
  }

  const int item = find_hovered_item();
  if (item == -1) {
    return;
  }
  if (type == DIA_OPT::SUBBOX) {
    ctr.option.set(link_sub_opt_set[item / value.size()], result[item % value.size()]);
  }
  else {
    sliderActive = true;
    sliderIndex = item;
    updateSliderValue(sliderIndex);
  }
}

void dialogOption::end_process() {
  sliderActive = false;
  sliderIndex = -1;
}

int dialogOption::get_height() {
  switch (type) {
    using enum DIA_OPT;
    case CHECK_ONLY:
      return itemRectSize + 4;
    case SUBBOX:
      return itemRectSize + 4 + link_sub_opt_set.size() * (boxH + boxRowSpacing);
    case SLIDER:
      return itemRectSize + boxW + max(0, static_cast<int>(value_set.size() - 1) * get_slider_spacing()) +
             (has_slider_labels() ? slider_label_size : 0);
    default:
      return 0;
  }
}

void dialogOption::render(int in_x, int in_y) {
  if (sliderActive) {
    updateSliderValue(sliderIndex);
  }

  x = in_x;
  y = in_y;

  bool opt_status = ctr.option.get(link_opt);
  bool inv_status = ctr.option.invalid(link_opt);

  auto col = inv_status ? ctr.bgMenuShade : (opt_status ? ctr.bgOpt : ctr.bgDark);

  drawRectangleLines(in_x, in_y, itemRectSize, itemRectSize, 3, col);

  if (opt_status) {
    drawRectangle(in_x + (itemRectSize - itemRectInnerSize) / 2.0f,
                  in_y + (itemRectSize - itemRectInnerSize) / 2.0f, itemRectInnerSize, itemRectInnerSize,
                  col);
  }
  switch (type) {
    using enum DIA_OPT;
    case SUBBOX:
      renderBox();
      break;
    case SLIDER:
      renderSlider();
      break;
    default:
      break;
  }

  // first element must exist
  drawTextEx(text[0], in_x + labelOffset, in_y + 5, ctr.bgDark, 255, itemFontSize);
}

void dialogOption::renderBox() {
  if (type != DIA_OPT::SUBBOX) {
    return;
  }

  constexpr int num_size = 15;

  const bool is_active = ctr.option.get(link_opt) && !ctr.option.invalid(link_opt);

  for (unsigned int row = 0; row < link_sub_opt_set.size(); ++row) {
    int x_start = x + boxOffset;
    const int y_start = y + boxOffset + row * (boxH + boxRowSpacing);

    for (unsigned int v = 0; v < value.size(); ++v) {
      const bool opt_selected = result[v] == ctr.option.get(link_sub_opt_set[row]);

      const colorRGB& col = opt_selected ? ctr.bgMenu : ctr.bgDark;
      const vec2 rtSize = measureTextEx(value[v], num_size);
      const float rtX = x_start + boxH / 2.0 - rtSize.x / 2 - 1;
      const float rtY = y_start + boxH / 2.0 - rtSize.y / 2 + 1 + (result[v] == 12 ? 1 : 0);

      if (opt_selected) {
        drawRectangle(x_start, y_start, boxW, boxH, is_active ? ctr.bgOpt2 : ctr.bgMenuShade);
      }
      else {
        drawRectangleLines(x_start, y_start, boxW, boxH, 2, is_active ? ctr.bgDark : ctr.bgMenuShade);
      }

      x_start += boxW + boxSpacing;

      drawTextEx(value[v], {rtX, rtY}, col, 255, num_size);
    }
    if (row + 1 < text.size()) {
      const float label_y = y_start + boxH / 2.0 - measureTextEx(text[row + 1], itemFontSize).y / 2;
      drawTextEx(text[row + 1], x_start, label_y, ctr.bgDark, 255, itemFontSize);
    }
  }
}

void dialogOption::renderSlider() {
  int x_start = x + boxOffset;

  for (unsigned int i = 0; i < result_set.size(); ++i) {
    int sub_opt_value = ctr.option.get(link_sub_opt_set[i]);
    const int y_start = get_slider_y(i);

    constexpr int w = sliderLineSize;

    if (has_slider_labels()) {
      const auto& label_col = ctr.option.get(link_opt) ? ctr.bgDark : ctr.bgMenuShade;
      const string amount = link_sub_opt_set[i] == OPTION::LEVEL_GAMMA
                                ? std::format("{:.2f}", sub_opt_value / 100.0)
                                : std::to_string(sub_opt_value);
      const int label_y = y_start - slider_label_size - 8;
      drawTextEx(text[i + 1], x_start, label_y, label_col, 255, slider_label_size);
      drawTextEx(amount, x_start + w - measureTextEx(amount, slider_label_size).x, label_y, label_col, 255,
                 slider_label_size);
    }

    drawLineEx(x_start, y_start, x_start + w, y_start, 2, ctr.bgMenuShade);

    constexpr int n_div = 4;
    constexpr int n_div2 = 4;

    for (int i = 0; i <= n_div; ++i) {
      const int x_space = i * w / n_div;
      constexpr int y_space = sliderLineDashSize;

      if (i != n_div) {
        for (int j = 1; j < n_div2; ++j) {
          const int x_space = i * w / n_div + j * w / n_div / n_div2;
          constexpr int y_space = sliderLineDashSize / 2;

          drawLineEx(x_start + x_space, y_start - y_space, x_start + x_space, y_start + y_space, 1,
                     ctr.bgMenuShade);
        }
      }

      drawLineEx(x_start + x_space, y_start - y_space, x_start + x_space, y_start + y_space, 2,
                 ctr.bgMenuShade);
    }
    const auto& [low, high] = result_set[i];
    const float p_ratio = find_slider_ratio(link_sub_opt_set[i], low, high);
    constexpr int p_size = sliderBoxSize;

    const auto& col = ctr.option.get(link_opt) ? ctr.bgOpt2 : ctr.bgMenuShade;

    drawRectangle(x_start + w * p_ratio - p_size / 2.0f, y_start - p_size / 2.0f, p_size, p_size, col);

    if (link_sub_opt_set[i] == OPTION::ORBIT_TURN) {
      const string seconds = std::to_string(sub_opt_value / 2) + (sub_opt_value % 2 ? ".5 s" : " s");
      const float text_y = y_start - measureTextEx(seconds, itemFontSize).y / 2;
      drawTextEx(seconds, x_start + w + p_size, text_y, ctr.bgDark, 255, itemFontSize);
    }
  }
}

void dialogOption::updateSliderValue(int index) {
  int x_start = x + boxOffset;
  constexpr int w = sliderLineSize;
  const auto& [low, high] = result_set[index];
  const double ratio = std::clamp(static_cast<double>(ctr.getMouseX() - x_start) / w, 0.0, 1.0);
  const OPTION opt = link_sub_opt_set[index];
  const double value = opt == OPTION::LEVEL_GAMMA ? low * std::pow(static_cast<double>(high) / low, ratio)
                                                  : low + ratio * (high - low);
  ctr.option.set(opt, std::lround(value));
}
