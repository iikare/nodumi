#include "dialog.h"

#include <algorithm>
#include <string>

#include "aghdef.h"
#include "cie2k.h"
#include "data.h"
#include "define.h"
#include "enum.h"
#include "menu.h"
#include "misc.h"
#include "wrap.h"

using std::fill;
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
  dialog_status.resize(static_cast<int>(PREF::NONE), false);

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

  mode_opts.resize(DISPLAY_NONE);
  mode_opts[DISPLAY_ORBIT].push_back(
      dialogOption(DIA_OPT::SUBBOX, OPTION::SET_ORBIT_SIDES, {OPTION::ORBIT_SIDES},
                   ctr.text.getStringSet("PREF_ORBIT_SIDES"), {"1", "2", "3", "4"}, {1, 2, 3, 4}));
  mode_opts[DISPLAY_TONNETZ].push_back(
      dialogOption(DIA_OPT::CHECK_ONLY, OPTION::TONNETZ_PATH, ctr.text.getStringSet("PREF_TONNETZ_PATH")));
  mode_opts[DISPLAY_STRINGS].push_back(dialogOption(DIA_OPT::CHECK_ONLY, OPTION::STRING_RESONANCE,
                                                    ctr.text.getStringSet("PREF_STRING_RESONANCE")));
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
  for (int mode = 0; c_pref_t == PREF::P4 && mode < DISPLAY_NONE; mode++) {
    if (pointInBox(getMousePosition(), get_mode_box(mode))) {
      return mode;
    }
  }
  return DISPLAY_NONE;
}

void dialogController::render() {
  if (get_status(DIALOG::PREFERENCES)) {
    renderPreference();
  }
  if (get_status(DIALOG::FILE)) {
    renderFile();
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

PREF dialogController::find_hovered_tab() const {
  const int prefSideMargin = ctr.getWidth() - ctr.prefWidth;
  const int prefTopMargin = ctr.getHeight() - ctr.prefHeight;
  int in_x = prefSideMargin / 2.0f + 12 + measureTextEx(ctr.text.getString("PREF_LABEL"), 24).x + 8;
  int in_y = prefTopMargin / 2.0f + 10;

  for (unsigned int n = 0; n < static_cast<int>(PREF::NONE); ++n) {
    if (pointInBox(getMousePosition(), {in_x, in_y, itemRectSize, itemRectSize})) {
      return static_cast<PREF>(n);
    }
    in_x += itemRectSize + 3;
  }
  return PREF::NONE;
}

bool dialogController::on_control() const {
  if (!get_status(DIALOG::PREFERENCES)) {
    return false;
  }
  const auto& opts = get_options();
  return find_hovered_tab() != PREF::NONE || find_hovered_mode() != DISPLAY_NONE ||
         std::any_of(opts.begin(), opts.end(), [](const auto& opt) { return opt.is_hovered(); });
}

void dialogController::process() {
  const PREF tab = find_hovered_tab();
  if (tab != PREF::NONE) {
    c_pref_t = tab;
  }
  show_mode(find_hovered_mode());

  for (auto& d_opt : get_options()) {
    d_opt.process();
  }
}

void dialogController::show_page(int page) {
  if (page < 1 || page > static_cast<int>(PREF::NONE)) {
    return;
  }
  // a slider on the old page may still be held
  end_process();
  c_pref_t = static_cast<PREF>(page - 1);
}

void dialogController::show_mode(int mode) {
  if (mode < 0 || mode >= DISPLAY_NONE) {
    return;
  }
  end_process();
  shown_mode = mode;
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

void dialogController::renderPreference() {
  const int prefSideMargin = ctr.getWidth() - ctr.prefWidth;
  const int prefTopMargin = ctr.getHeight() - ctr.prefHeight;
  drawRectangle(prefSideMargin / 2.0f, prefTopMargin / 2.0f, ctr.prefWidth, ctr.prefHeight, ctr.bgMenu);

  const int pref_fsize = 25;
  drawTextEx(ctr.text.getString("PREF_LABEL"), prefSideMargin / 2.0f + 12, prefTopMargin / 2.0f + 12,
             ctr.bgDark, 255, pref_fsize);

  string menu_label = ctr.text.getString(dia_menu_label.find(c_pref_t)->second);
  // vec2 menu_label_size = measureTextEx(menu_label);

  int in_x = prefSideMargin / 2.0f + 12 + measureTextEx(ctr.text.getString("PREF_LABEL"), pref_fsize).x + 8;
  int in_y = prefTopMargin / 2.0f + 9;
  // int in_l_x = (ctr.getWidth() + ctr.prefWidth)/2.0f - menu_label_size.x -
  // 12;
  int in_l_y = in_y + 6;

  for (unsigned int n = 0; n < static_cast<int>(PREF::NONE); ++n) {
    bool active = static_cast<PREF>(n) == c_pref_t;
    auto col = active ? ctr.bgOpt2 : ctr.bgDark;

    drawRectangleLines(in_x, in_y, itemRectSize, itemRectSize, 3, col);
    if (active) {
      drawRectangle(in_x + (itemRectSize - itemRectInnerSize) / 2.0f,
                    in_y + (itemRectSize - itemRectInnerSize) / 2.0f, itemRectInnerSize, itemRectInnerSize,
                    col);
    }
    in_x += itemRectSize + 3;
  }
  drawTextEx(menu_label, in_x, in_l_y, ctr.bgDark);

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

void dialogController::renderFile() {
  const int fileSideMargin = ctr.getWidth() - ctr.fileWidth;
  const int fileTopMargin = ctr.getHeight() - ctr.fileHeight;
  drawRectangle(fileSideMargin / 2.0f, fileTopMargin / 2.0f, ctr.fileWidth, ctr.fileHeight, ctr.bgMenu);

  int begin_x = fileSideMargin / 2.0f + 12;
  int begin_y = fileTopMargin / 2.0f + 12;
  string file_label_str = ctr.text.getString("FILE_INFO_LABEL");
  const int file_label_fsize = 25;
  vec2 file_label_size = measureTextEx(file_label_str, file_label_fsize);
  drawTextEx(file_label_str, begin_x, begin_y, ctr.bgDark, 255, file_label_fsize);

  vector<string> file_labels = {
      "FILE_TYPE",
      "FILE_NOTE_COUNT",
      "FILE_MEASURE_COUNT",
      "FILE_TRACK_COUNT",
  };

  vector<pair<string, string>> file_infos;
  for (const auto& i : file_labels) {
    string i_res = "";
    if (i == "FILE_TYPE") {
      if (ctr.getLiveState()) {
        i_res = "N/A (live)";
      }
      else {
        fileType ft = ctr.getFileType();
        switch (ft) {
          case FILE_MIDI:
            i_res = "MIDI";
            break;
          case FILE_MKI:
            i_res = "MKI";
            break;
          default:
            break;
        }
      }
    }
    else if (i == "FILE_NOTE_COUNT") {
      i_res = to_string(ctr.getNoteCount());
    }
    else if (i == "FILE_MEASURE_COUNT") {
      i_res = to_string(ctr.getMeasureCount());
    }
    else if (i == "FILE_TRACK_COUNT") {
      i_res = to_string(ctr.getTrackCount());
    }
    file_infos.push_back(make_pair(ctr.text.getString(i), i_res));
  }

  begin_y += file_label_size.y + 4;

  for (const auto& i : file_infos) {
    vec2 if_size = measureTextEx(i.first, itemFontSize);
    drawTextEx(i.first, begin_x, begin_y, ctr.bgDark, 255, itemFontSize);

    vec2 is_size = measureTextEx(i.second, itemFontSize);
    int begin_s_x = ctr.getWidth() / 2.0f - 4 - is_size.x;
    drawTextEx(i.second, begin_s_x, begin_y, ctr.bgDark, 255, itemFontSize);

    begin_y += max(if_size.y, is_size.y) + 4;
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
  // double iconBoxHeight = ctr.getImage("ICON").height*iconScale +
  // borderMargin;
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
  const auto hoverDialog = [&](bool diaDisplay, int x, int y, int w, int h) {
    if (diaDisplay) {
      const rect boundingBox = {x, y, w, h};
      if (pointInBox(getMousePosition(), boundingBox)) {
        return true;
      }
    }
    return false;
  };
  return hoverDialog(get_status(DIALOG::PREFERENCES), ctr.getWidth() / 2 - ctr.prefWidth / 2,
                     ctr.getHeight() / 2 - ctr.prefHeight / 2, ctr.prefWidth, ctr.prefHeight) ||
         hoverDialog(get_status(DIALOG::FILE), ctr.getWidth() / 2 - ctr.fileWidth / 2,
                     ctr.getHeight() / 2 - ctr.fileHeight / 2, ctr.fileWidth, ctr.fileHeight) ||
         hoverDialog(get_status(DIALOG::INFO), ctr.getWidth() / 2 - ctr.infoWidth / 2,
                     ctr.getHeight() / 2 - ctr.infoHeight / 2, ctr.infoWidth, ctr.infoHeight);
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
  }
  dialog_status[static_cast<int>(d)] = value;
}

void dialogController::invert_status(DIALOG d) {
  if (d == DIALOG::NONE) {
    logW(LL_WARN, "invalid dialog option:", static_cast<int>(d));
  }
  dialog_status[static_cast<int>(d)] = !dialog_status[static_cast<int>(d)];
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
