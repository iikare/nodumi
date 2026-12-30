#include "dialog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "aghdef.h"
#include "cie2k.h"
#include "data.h"
#include "define.h"
#include "enum.h"
#include "menu.h"
#include "misc.h"
#include "wrap.h"

using std::array;
using std::fill;
using std::pair;
using std::string;

namespace {

void draw_dashed_rect(int x, int y, int w, int h, const colorRGB& col) {
  constexpr int thickness = 2;
  constexpr int target_period = 14;
  // dashes start and end at the corners
  const auto draw_side = [&](int length, const auto& draw_dash) {
    const int gaps = max(1, length / target_period);
    const float dash = length / (1 + gaps * 1.75f);
    for (int i = 0; i <= gaps; i++) {
      draw_dash(i * dash * 1.75f, dash);
    }
  };
  draw_side(w, [&](float start, float dash) {
    drawRectangle(x + start, y, dash, thickness, col);
    drawRectangle(x + start, y + h - thickness, dash, thickness, col);
  });
  draw_side(h, [&](float start, float dash) {
    drawRectangle(x, y + start, thickness, dash, col);
    drawRectangle(x + w - thickness, y + start, thickness, dash, col);
  });
}

}  // namespace

void dialogController::init() {
  for (unsigned int n = 0; n < static_cast<int>(PREF::NONE); ++n) {
    dia_opts.insert(make_pair(static_cast<PREF>(n), vector<dialogOption>{}));
  }
  dialog_status.resize(static_cast<int>(DIALOG::INFO) + 1, false);

  dia_opts.find(PREF::P1)->second.push_back(dialogOption(DIA_OPT::CHECK_ONLY, OPTION::SCALE_VELOCITY,
                                                         ctr.text.getStringSet("PREF_SCALE_VELOCITY")));
  dia_opts.find(PREF::P1)->second.push_back(dialogOption(DIA_OPT::CHECK_ONLY, OPTION::TRACK_DIVISION_MIDI,
                                                         ctr.text.getStringSet("PREF_TRACK_DIVIDE_MIDI")));
  dia_opts.find(PREF::P1)->second.push_back(dialogOption(DIA_OPT::CHECK_ONLY, OPTION::TRACK_DIVISION_LIVE,
                                                         ctr.text.getStringSet("PREF_TRACK_DIVIDE_LIVE")));
  dia_opts.find(PREF::P1)->second.push_back(
      dialogOption(DIA_OPT::SUBBOX, OPTION::SET_HAND_RANGE, {OPTION::HAND_RANGE},
                   ctr.text.getStringSet("PREF_HAND_RANGE"), {"8", "9", "10", "11"}, {12, 14, 16, 17}));
  dia_opts.find(PREF::P1)->second.push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::USE_LSTM, ctr.text.getStringSet("PREF_USE_LSTM")));
  dia_opts.find(PREF::P1)->second.push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::SHOW_DYNAMICS, ctr.text.getStringSet("PREF_SHOW_DYNAMICS")));
  dia_opts.find(PREF::P1)->second.push_back(
      dialogOption(DIA_OPT::SUBBOX, OPTION::SET_QUANTIZE, {OPTION::QUANTIZE_MIDI, OPTION::QUANTIZE_LIVE},
                   ctr.text.getStringSet("PREF_QUANTIZE", "PREF_QUANTIZE_MIDI", "PREF_QUANTIZE_LIVE"),
                   {"64", "32", "16", "8"}, {1, 2, 4, 8}));
  dia_opts.find(PREF::P1)->second.push_back(dialogOption(DIA_OPT::CHECK_ONLY, OPTION::FOLLOW_TEMPO_MIDI,
                                                         ctr.text.getStringSet("PREF_FOLLOW_TEMPO_MIDI")));
  dia_opts.find(PREF::P1)->second.push_back(dialogOption(DIA_OPT::CHECK_ONLY, OPTION::FOLLOW_TEMPO_LIVE,
                                                         ctr.text.getStringSet("PREF_FOLLOW_TEMPO_LIVE")));
  dia_opts.find(PREF::P1)->second.push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::LIMIT_FPS, ctr.text.getStringSet("PREF_LIMIT_FPS")));
  dia_opts.find(PREF::P1)->second.push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::GPU_ENCODER, ctr.text.getStringSet("PREF_GPU_ENCODER")));

  dia_opts.find(PREF::P2)->second.push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::PARTICLE, ctr.text.getStringSet("PREF_PARTICLE")));
  dia_opts.find(PREF::P2)->second.push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::GLOW, ctr.text.getStringSet("PREF_GLOW")));
  dia_opts.find(PREF::P2)->second.push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::SMOOTH_EDGES, ctr.text.getStringSet("PREF_SMOOTH_EDGES")));
  dia_opts.find(PREF::P2)->second.push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::SHOW_PEDAL, ctr.text.getStringSet("PREF_SHOW_PEDAL")));
  dia_opts.find(PREF::P2)->second.push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::DYNAMIC_LABEL, ctr.text.getStringSet("PREF_DYNAMIC_LABEL")));
  dia_opts.find(PREF::P2)->second.push_back(dialogOption(
      OPTION::SHADOW, {OPTION::SHADOW_DISTANCE, OPTION::SHADOW_ANGLE},
      ctr.text.getStringSet("PREF_SHADOW", "PREF_ANGLE"), {{"0", "20"}, {"0", "360"}}, {{0, 20}, {0, 360}}));
  dia_opts.find(PREF::P2)->second.push_back(dialogOption(DIA_OPT::CHECK_ONLY, OPTION::NOW_LINE_USE_OVERLAY,
                                                         ctr.text.getStringSet("PREF_NOW_LINE_USE_OVERLAY")));

  dia_opts.find(PREF::P3)->second.push_back(dialogOption(OPTION::SET_DARKEN_IMAGE, {OPTION::DARKEN_IMAGE},
                                                         ctr.text.getStringSet("PREF_IMAGE_DARKEN"),
                                                         {{"0", "255"}}, {{0, 255}}));
  auto cie_opt_vec = vector<cie2k::TYPE>{cie2k::TYPE::CIE_00, cie2k::TYPE::CIE_94, cie2k::TYPE::CIE_76};
  dia_opts.find(PREF::P3)->second.push_back(
      dialogOption(DIA_OPT::SUBBOX, OPTION::SET_CIE_FUNCTION, {OPTION::CIE_FUNCTION},
                   ctr.text.getStringSet("PREF_CIE_FUNCTION"), {"00", "94", "76"}, convertEnum(cie_opt_vec)));
  dia_opts.find(PREF::P3)->second.push_back(dialogOption(
      OPTION::USE_LEVEL_CONTROL, {OPTION::LEVEL_CONTROL_R, OPTION::LEVEL_CONTROL_G, OPTION::LEVEL_CONTROL_B},
      ctr.text.getStringSet("PREF_LEVEL_CONTROL"), {{"0", "255"}, {"0", "255"}, {"0", "255"}},
      {{0, 255}, {0, 255}, {0, 255}}));
  dia_opts.find(PREF::P3)->second.push_back(
      dialogOption(OPTION::USE_LEVELS,
                   {OPTION::LEVEL_BLACK, OPTION::LEVEL_WHITE, OPTION::LEVEL_GAMMA, OPTION::LEVEL_OUT_BLACK,
                    OPTION::LEVEL_OUT_WHITE},
                   ctr.text.getStringSet("PREF_LEVELS", "PREF_LEVEL_BLACK", "PREF_LEVEL_WHITE",
                                         "PREF_LEVEL_GAMMA", "PREF_LEVEL_OUT_BLACK", "PREF_LEVEL_OUT_WHITE"),
                   {{"0", "255"}, {"0", "255"}, {"0.1", "10"}, {"0", "255"}, {"0", "255"}},
                   {{0, 255}, {0, 255}, {MIN_GAMMA, MAX_GAMMA}, {0, 255}, {0, 255}}));

  mode_opts.resize(DISPLAY_NONE);
  mode_opts[DISPLAY_STRINGS].push_back(dialogOption(DIA_OPT::CHECK_ONLY, OPTION::STRING_RESONANCE,
                                                    ctr.text.getStringSet("PREF_STRING_RESONANCE")));
  mode_opts[DISPLAY_ORBIT].push_back(
      dialogOption(DIA_OPT::SUBBOX, OPTION::SET_ORBIT_SIDES, {OPTION::ORBIT_SIDES},
                   ctr.text.getStringSet("PREF_ORBIT_SIDES"), {"1", "2", "3", "4"}, {1, 2, 3, 4}));
  mode_opts[DISPLAY_ORBIT].push_back(dialogOption(OPTION::SET_ORBIT_TURN, {OPTION::ORBIT_TURN},
                                                  ctr.text.getStringSet("PREF_ORBIT_TURN"), {{"1", "9"}},
                                                  {{MIN_ORBIT_TURN, MAX_ORBIT_TURN}}));
  mode_opts[DISPLAY_TONNETZ].push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::TONNETZ_PATH, ctr.text.getStringSet("PREF_TONNETZ_PATH")));
}

const vector<dialogOption>& dialogController::get_options() const {
  return c_pref_t == PREF::P4 ? mode_opts[shown_mode] : dia_opts.find(c_pref_t)->second;
}

vector<dialogOption>& dialogController::get_options() {
  return c_pref_t == PREF::P4 ? mode_opts[shown_mode] : dia_opts.find(c_pref_t)->second;
}

rect dialogController::get_mode_box(int mode) const {
  return {getItemX(0) + mode * (mode_box_size + mode_box_spacing), getItemY(0), mode_box_size, mode_box_size};
}

int dialogController::find_hovered_mode() const {
  const bool is_shown = get_status(DIALOG::PREFERENCES) && c_pref_t == PREF::P4;
  for (int mode = 0; is_shown && mode < DISPLAY_NONE; mode++) {
    if (pointInBox(getMousePosition(), get_mode_box(mode))) {
      return mode;
    }
  }
  return DISPLAY_NONE;
}

void dialogController::render(const note_scene& scene) {
  if (get_status(DIALOG::PREFERENCES)) {
    renderPreference();
  }
  if (get_status(DIALOG::FILE)) {
    render_file(scene);
  }
  if (get_status(DIALOG::INFO)) {
    renderInfo();
  }
}

int dialogController::getItemX(int pos) const {
  const int prefSideMargin = ctr.getWidth() - ctr.prefWidth;
  return prefSideMargin / 2.0 + prefItemXSpacing + (ctr.prefWidth / 2.0 * pos) - prefItemXSpacing / 2.0 -
         itemRectSize / 2.0 + ((pos == 0) ? 20 : 2);
}

int dialogController::getItemY(int pos) const {
  const int prefTopMargin = ctr.getHeight() - ctr.prefHeight;
  return prefTopMargin / 2.0 + prefItemYSpacing * pos + 6 + itemFontSize / 2.0 - itemRectSize / 2.0 + 40;
}

rect dialogController::get_area(DIALOG d) const {
  const auto [width, height] = d == DIALOG::PREFERENCES ? pair(ctr.prefWidth, ctr.prefHeight)
                               : d == DIALOG::FILE      ? pair(ctr.fileWidth, ctr.fileHeight)
                                                        : pair(ctr.infoWidth, ctr.infoHeight);
  return {(ctr.getWidth() - width) / 2, (ctr.getHeight() - height) / 2, width, height};
}

int dialogController::get_page() const {
  return get_status(DIALOG::FILE) ? static_cast<int>(file_page) : static_cast<int>(c_pref_t);
}

int dialogController::get_page_count() const {
  return get_status(DIALOG::FILE) ? static_cast<int>(FILE_PAGE::NONE) : static_cast<int>(PREF::NONE);
}

string dialogController::get_title() const {
  return ctr.text.getString(get_status(DIALOG::FILE) ? "FILE_INFO_LABEL" : "PREF_LABEL");
}

rect dialogController::get_tab_box(int tab) const {
  constexpr int spacing = 3;
  const rect area = get_area(get_status(DIALOG::FILE) ? DIALOG::FILE : DIALOG::PREFERENCES);
  const int left = area.x + 12 + measureTextEx(get_title(), prefLabelSize).x + 8;
  return {left + tab * (itemRectSize + spacing), area.y + 9, itemRectSize, itemRectSize};
}

int dialogController::find_hovered_tab() const {
  for (int tab = 0; has_pages() && tab < get_page_count(); tab++) {
    if (pointInBox(getMousePosition(), get_tab_box(tab))) {
      return tab;
    }
  }
  return -1;
}

bool dialogController::on_control() const {
  if (find_hovered_tab() >= 0 || find_hovered_mode() != DISPLAY_NONE) {
    return true;
  }
  return get_status(DIALOG::PREFERENCES) &&
         std::ranges::any_of(get_options(), [](const auto& opt) { return opt.is_hovered(); });
}

void dialogController::process() {
  show_page(find_hovered_tab() + 1);
  show_mode(find_hovered_mode());

  if (get_status(DIALOG::PREFERENCES)) {
    for (auto& d_opt : get_options()) {
      d_opt.process();
    }
  }
}

void dialogController::show_page(int page) {
  if (page < 1 || page > get_page_count()) {
    return;
  }
  if (get_status(DIALOG::FILE)) {
    file_page = static_cast<FILE_PAGE>(page - 1);
    return;
  }
  // a slider on the old page may still be held
  end_process();
  c_pref_t = static_cast<PREF>(page - 1);
}

void dialogController::follow_mode(int mode) {
  for (dialogOption& opt : dia_opts.find(PREF::P2)->second) {
    if (any_of(opt.get_option(), OPTION::GLOW, OPTION::BAR_GLOW)) {
      opt.set_option(get_glow_option(mode));
    }
  }
}

void dialogController::show_mode(int mode) {
  if (mode < 0 || mode >= DISPLAY_NONE) {
    return;
  }
  end_process();
  shown_mode = mode;
}

void dialogController::scroll(float wheel) {
  const auto is_on_row = [](const rect& first, const rect& last) {
    return pointInBox(getMousePosition(), {first.x, first.y, last.x + last.width - first.x, first.height});
  };
  const int pages = get_page_count();
  const bool on_pages = has_pages() && is_on_row(get_tab_box(0), get_tab_box(pages - 1));
  const bool on_modes = get_status(DIALOG::PREFERENCES) && c_pref_t == PREF::P4 &&
                        is_on_row(get_mode_box(0), get_mode_box(DISPLAY_NONE - 1));
  const bool on_list = !on_pages && get_status(DIALOG::FILE) && hover();
  if (!on_pages && !on_modes && !on_list) {
    wheel_rest = 0;
    return;
  }
  wheel_rest += wheel;
  const int notches = wheel_rest;
  if (notches == 0) {
    return;
  }
  wheel_rest -= notches;
  if (on_pages) {
    show_page(std::clamp(get_page() - notches, 0, pages - 1) + 1);
  }
  else if (on_list) {
    constexpr int rows_per_notch = 3;
    ctr.info.scroll(file_page, -notches * rows_per_notch);
  }
  else {
    show_mode(std::clamp(shown_mode - notches, 0, DISPLAY_NONE - 1));
  }
}

void dialogController::end_process() {
  for (auto& d_opt : get_options()) {
    d_opt.end_process();
  }
}

void dialogController::render_modes() const {
  for (int mode = 0; mode < DISPLAY_NONE; mode++) {
    const rect box = get_mode_box(mode);
    const bool active = mode == shown_mode;
    const colorRGB& col = active ? ctr.bgOpt2 : ctr.bgDark;
    drawRectangleLines(box.x, box.y, box.width, box.height, 2, col);
    if (active) {
      constexpr int margin = (mode_box_size - mode_box_inner_size) / 2;
      drawRectangle(box.x + margin, box.y + margin, mode_box_inner_size, mode_box_inner_size, col);
    }
  }
  const rect after = get_mode_box(DISPLAY_NONE);
  const string label = ctr.generateMenuLabels(CONTENT_DISPLAY)[shown_mode];
  const float label_y = after.y + (after.height - measureTextEx(label).y) / 2;
  drawTextEx(label, after.x, label_y, ctr.bgDark);

  if (get_options().empty()) {
    drawTextEx(ctr.text.getString("PREF_MODE_EMPTY"), getItemX(0), getItemY(1) + 5, ctr.bgMenuShade, 255,
               itemFontSize);
  }
}

int dialogController::render_tabs(const string& label) const {
  const rect area = get_area(get_status(DIALOG::FILE) ? DIALOG::FILE : DIALOG::PREFERENCES);
  drawRectangle(area.x, area.y, area.width, area.height, ctr.bgMenu);
  drawTextEx(get_title(), area.x + 12, area.y + 12, ctr.bgDark, 255, prefLabelSize);

  for (int tab = 0; tab < get_page_count(); tab++) {
    const rect box = get_tab_box(tab);
    const bool active = tab == get_page();
    const colorRGB& col = active ? ctr.bgOpt2 : ctr.bgDark;
    drawRectangleLines(box.x, box.y, box.width, box.height, 3, col);
    if (active) {
      constexpr int margin = (itemRectSize - itemRectInnerSize) / 2;
      drawRectangle(box.x + margin, box.y + margin, itemRectInnerSize, itemRectInnerSize, col);
    }
  }
  const rect after = get_tab_box(get_page_count());
  drawTextEx(label, after.x, after.y + 6, ctr.bgDark);
  return after.x + measureTextEx(label).x;
}

void dialogController::render_file(const note_scene& scene) {
  const int left = render_tabs(ctr.text.getString("FILE_P" + to_string(get_page() + 1)));
  const rect area = get_area(DIALOG::FILE);
  const int right = area.x + area.width - 12;
  constexpr int name_margin = 20;
  const string name = fit_text(ctr.getFilePath(), right - left - name_margin, itemFontSize);
  // centered on the title by the height of tall letters, which is the same for every name
  const float title_center =
      area.y + 12 + ctr.getFont(DEFAULT_FONT, prefLabelSize).find_middle(get_title()).y;
  const float name_center = ctr.getFont(DEFAULT_FONT, itemFontSize).find_middle("d").y;
  const int name_y = std::floor(title_center - name_center);
  drawTextEx(name, right - measureTextEx(name, itemFontSize).x, name_y, ctr.bgOpt2, 255, itemFontSize);
  ctr.info.render(scene, area, file_page);
}

void dialogController::renderPreference() {
  render_tabs(ctr.text.getString(dia_menu_label.find(c_pref_t)->second));

  if (c_pref_t == PREF::P4) {
    render_modes();
  }

  int x_sum = getItemX(0);
  int y_sum = getItemY(get_first_row());

  for (auto& i : get_options()) {
    if (y_sum + i.get_height() > (ctr.getHeight() + ctr.prefHeight) / 2.0 - optBottomMargin) {
      x_sum = getItemX(1);
      y_sum = getItemY(get_first_row());
    }
    i.render(x_sum, y_sum);
    y_sum += i.get_height();
  }
}

void dialogController::renderInfo() {
  const int infoSideMargin = ctr.getWidth() - ctr.infoWidth;
  const int infoTopMargin = ctr.getHeight() - ctr.infoHeight;
  drawRectangle(infoSideMargin / 2.0f, infoTopMargin / 2.0f, ctr.infoWidth, ctr.infoHeight, ctr.bgMenu);

  vec2 iconTextVec = measureTextEx(W_NAME, iconTextSize);
  double iconTextHeight = iconTextVec.y;
  double iconBoxWidth =
      iconTextVec.x + ctr.getImage("ICON").width * iconScale + borderMargin * 2 - iconTextAdjust;
  double iconTextX = infoSideMargin / 2.0f + (ctr.infoWidth - iconBoxWidth) / 2.0f +
                     ctr.getImage("ICON").width * iconScale + borderMargin - iconTextAdjust;
  double iconTextY = infoTopMargin / 2.0f + ctr.getImage("ICON").height * iconScale / 2.0f + borderMargin -
                     iconTextHeight / 2.0f;

  drawTextEx(W_NAME, iconTextX, iconTextY, ctr.bgIcon, 255, iconTextSize);
  vec2 iconPos = {
      static_cast<float>(infoSideMargin / 2.0f + (ctr.infoWidth - iconBoxWidth) / 2.0f + borderMargin),
      static_cast<float>(infoTopMargin / 2.0f + borderMargin)};
  drawTextureEx(ctr.getImage("ICON"), iconPos, 0.3);

  string build_deps = ctr.text.getString("INFO_BOX_BUILD_FLAGS") + " " +
                      string(ctr.input.lstm_enabled() ? "+" : "-") + "torch";
  double build_deps_height = measureTextEx(build_deps).y;
  drawTextEx(build_deps, infoSideMargin / 2.0f + borderMargin,
             infoTopMargin / 2.0f + ctr.infoHeight - build_deps_height - borderMargin - 22, ctr.bgDark);

  double copySymWidth = measureTextEx(copySym, copySymSize).x;
  double copyWidth = measureTextEx(copy).x;
  double copyHeight = measureTextEx(copy).y;
  double licenseWidth = measureTextEx(ctr.text.getString("INFO_BOX_LICENSE_GPL3")).x;

  drawTextEx(ctr.text.getString("INFO_BOX_BUILD_DATE") + " " + string(BUILD_DATE),
             infoSideMargin / 2.0f + borderMargin, infoTopMargin / 2.0f + ctr.infoHeight - borderMargin - 20,
             ctr.bgDark);

  auto versionString = ctr.text.getString("INFO_BOX_VER") + " " + string(W_VER);
#if !defined(TARGET_REL)
  versionString += " - " + string(COMMIT_HASH);
#endif

  drawTextEx(versionString, infoSideMargin / 2.0f + borderMargin,
             infoTopMargin / 2.0f + ctr.infoHeight + copyHeight - borderMargin - 20, ctr.bgDark);

  drawTextEx(copySym, infoSideMargin / 2.0f + ctr.infoWidth - borderMargin - copySymWidth - copyWidth,
             infoTopMargin / 2.0f + ctr.infoHeight - borderMargin - 20, ctr.bgDark, 255, copySymSize);
  drawTextEx(copy, infoSideMargin / 2.0f + ctr.infoWidth - borderMargin - copyWidth,
             infoTopMargin / 2.0f + ctr.infoHeight - borderMargin - 20, ctr.bgDark);
  drawTextEx(ctr.text.getString("INFO_BOX_LICENSE_GPL3"),
             infoSideMargin / 2.0f + ctr.infoWidth - borderMargin - licenseWidth,
             infoTopMargin / 2.0f + ctr.infoHeight + copyHeight - borderMargin - 20, ctr.bgDark);
}

void dialogController::render_drop() {
  drawRectangle(0, 0, ctr.getWidth(), ctr.getHeight(), ctr.bgDark, 150);

  const int x = (ctr.getWidth() - drop_width) / 2;
  const int y = (ctr.getHeight() - drop_height) / 2;
  drawRectangle(x, y, drop_width, drop_height, ctr.bgMenu);
  constexpr int outline_margin = 10;
  draw_dashed_rect(x + outline_margin, y + outline_margin, drop_width - 2 * outline_margin,
                   drop_height - 2 * outline_margin, ctr.bgOpt2);

  const auto draw_centered = [](const string& msg, int center_x, int top, int size) {
    drawTextEx(msg, center_x - measureTextEx(msg, size).x / 2, top, ctr.bgDark, 255, size);
  };
  draw_centered(ctr.text.getString("DROP_LABEL"), x + drop_width / 2, y + 28, 25);

  constexpr int icon_width = 84;
  constexpr int icon_height = 60;
  const int icon_y = y + 78;
  const int label_y = icon_y + icon_height + 14;
  const auto draw_frame = [&](int center_x) {
    drawRectangle(center_x - icon_width / 2, icon_y, icon_width, icon_height, ctr.bgLight);
    drawRectangleLines(center_x - icon_width / 2, icon_y, icon_width, icon_height, 3, ctr.bgDark);
    return center_x - icon_width / 2;
  };

  // notes on a now line
  const int file_x = x + drop_width * 3 / 10;
  const int roll_x = draw_frame(file_x);
  drawRectangle(roll_x + 30, icon_y + 3, 1, icon_height - 6, ctr.bgDark);
  drawRectangle(roll_x + 10, icon_y + 24, 14, 5, ctr.bgOpt2);
  drawRectangle(roll_x + 26, icon_y + 17, 18, 5, ctr.bgOpt2);
  drawRectangle(roll_x + 46, icon_y + 11, 10, 5, ctr.bgOpt2);
  drawRectangle(roll_x + 58, icon_y + 20, 16, 5, ctr.bgOpt2);
  drawRectangle(roll_x + 10, icon_y + 44, 30, 5, ctr.bgOpt);
  drawRectangle(roll_x + 42, icon_y + 38, 32, 5, ctr.bgOpt);
  draw_centered(ctr.text.getString("DROP_FILE"), file_x, label_y, itemFontSize);

  // hills under a sun
  const int image_x = x + drop_width * 7 / 10;
  const float hill_x = draw_frame(image_x);
  const float ground = icon_y + icon_height - 3;
  const vec2 hill_top[] = {{hill_x + 3, ground - 12},
                           {hill_x + 28, ground - 32},
                           {hill_x + 46, ground - 14},
                           {hill_x + 58, ground - 24},
                           {hill_x + icon_width - 3, ground - 6}};
  vec2 hill_bottom[std::size(hill_top)];
  for (unsigned int i = 0; i < std::size(hill_top); i++) {
    hill_bottom[i] = {hill_top[i].x, ground};
  }
  draw_aa_strip(hill_top, hill_bottom, std::size(hill_top), ctr.bgOpt2);
  drawRing({hill_x + 62, icon_y + 17.0f}, 0, 7, ctr.bgOpt);
  draw_centered(ctr.text.getString("DROP_IMAGE"), image_x, label_y, itemFontSize);
}

bool dialogController::hover() {
  return std::ranges::any_of(array{DIALOG::PREFERENCES, DIALOG::FILE, DIALOG::INFO}, [&](DIALOG d) {
    return get_status(d) && pointInBox(getMousePosition(), get_area(d));
  });
}

bool dialogController::is_shown() const {
  return std::ranges::find(dialog_status, true) != dialog_status.end();
}

bool dialogController::get_status(DIALOG d) const {
  if (d == DIALOG::NONE) {
    logW(LL_WARN, "invalid dialog option:", static_cast<int>(d));
    return false;
  }
  return dialog_status[static_cast<int>(d)];
}

void dialogController::set_status(DIALOG d, bool value) {
  if (d == DIALOG::NONE) {
    logW(LL_WARN, "invalid dialog option:", static_cast<int>(d));
    return;
  }
  dialog_status[static_cast<int>(d)] = value;
}

void dialogController::clear_status() { fill(dialog_status.begin(), dialog_status.end(), false); }

void dialogController::close() {
  end_process();
  clear_status();
}

void dialogController::clear_invert_status(DIALOG d) {
  bool d_o = get_status(d);
  clear_status();
  set_status(d, !d_o);
}
