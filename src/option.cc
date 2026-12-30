#include "option.h"

#include "cie2k.h"
#include "data.h"
#include "define.h"
#include "enum.h"
#include "gl.h"

OPTION get_glow_option(int display_mode) {
  return display_mode == DISPLAY_BAR ? OPTION::BAR_GLOW : OPTION::GLOW;
}

optionController::optionController() {
  opts.resize(static_cast<int>(OPTION::NONE), 0);
  opts[static_cast<int>(OPTION::TRACK_DIVISION_LIVE)] = true;
  opts[static_cast<int>(OPTION::TRACK_DIVISION_MIDI)] = true;
  opts[static_cast<int>(OPTION::SET_HAND_RANGE)] = false;
  opts[static_cast<int>(OPTION::HAND_RANGE)] = MAX_HAND_RANGE;
  opts[static_cast<int>(OPTION::SET_DARKEN_IMAGE)] = false;
  opts[static_cast<int>(OPTION::CIE_FUNCTION)] = static_cast<int>(cie2k::TYPE::CIE_00);
  opts[static_cast<int>(OPTION::SET_CIE_FUNCTION)] = false;
  opts[static_cast<int>(OPTION::DARKEN_IMAGE)] = 255;
  opts[static_cast<int>(OPTION::DYNAMIC_LABEL)] = true;
  opts[static_cast<int>(OPTION::PARTICLE)] = false;
  opts[static_cast<int>(OPTION::SCALE_VELOCITY)] = false;
  opts[static_cast<int>(OPTION::SHADOW)] = false;
  opts[static_cast<int>(OPTION::SHADOW_DISTANCE)] = 5;
  opts[static_cast<int>(OPTION::SHADOW_ANGLE)] = 135;
  opts[static_cast<int>(OPTION::NOW_LINE_USE_OVERLAY)] = false;
  opts[static_cast<int>(OPTION::USE_LEVEL_CONTROL)] = false;
  opts[static_cast<int>(OPTION::LEVEL_CONTROL_R)] = 255;
  opts[static_cast<int>(OPTION::LEVEL_CONTROL_G)] = 255;
  opts[static_cast<int>(OPTION::LEVEL_CONTROL_B)] = 255;
  opts[static_cast<int>(OPTION::LEVEL_WHITE)] = 255;
  opts[static_cast<int>(OPTION::LEVEL_GAMMA)] = 100;
  opts[static_cast<int>(OPTION::LEVEL_OUT_WHITE)] = 255;
  opts[static_cast<int>(OPTION::LIMIT_FPS)] = true;
  opts[static_cast<int>(OPTION::SET_QUANTIZE)] = true;
  opts[static_cast<int>(OPTION::QUANTIZE_LIVE)] = 4;  // in 64ths
  opts[static_cast<int>(OPTION::QUANTIZE_MIDI)] = 2;
  opts[static_cast<int>(OPTION::SMOOTH_EDGES)] = true;
  opts[static_cast<int>(OPTION::GLOW)] = true;
  opts[static_cast<int>(OPTION::BAR_GLOW)] = false;
  opts[static_cast<int>(OPTION::GPU_ENCODER)] = true;
  opts[static_cast<int>(OPTION::FOLLOW_TEMPO_LIVE)] = true;
  opts[static_cast<int>(OPTION::FOLLOW_TEMPO_MIDI)] = true;
  opts[static_cast<int>(OPTION::SHOW_DYNAMICS)] = true;
  opts[static_cast<int>(OPTION::SET_ORBIT_SIDES)] = true;
  opts[static_cast<int>(OPTION::ORBIT_SIDES)] = 3;
  opts[static_cast<int>(OPTION::SET_ORBIT_TURN)] = true;
  opts[static_cast<int>(OPTION::ORBIT_TURN)] = 6;
  opts[static_cast<int>(OPTION::TONNETZ_PATH)] = true;
  opts[static_cast<int>(OPTION::STRING_RESONANCE)] = true;
}

void optionController::invert(OPTION opt) {
  switch (opt) {
    case OPTION::TRACK_DIVISION_LIVE:
    case OPTION::TRACK_DIVISION_MIDI:
    case OPTION::DYNAMIC_LABEL:
    case OPTION::SET_HAND_RANGE:
    case OPTION::USE_LSTM:
    case OPTION::SET_DARKEN_IMAGE:
    case OPTION::SET_CIE_FUNCTION:
    case OPTION::SET_QUANTIZE:
    case OPTION::PARTICLE:
    case OPTION::SCALE_VELOCITY:
    case OPTION::SHADOW:
    case OPTION::LIMIT_FPS:
    case OPTION::NOW_LINE_USE_OVERLAY:
    case OPTION::USE_LEVEL_CONTROL:
    case OPTION::USE_LEVELS:
    case OPTION::SMOOTH_EDGES:
    case OPTION::GLOW:
    case OPTION::BAR_GLOW:
    case OPTION::GPU_ENCODER:
    case OPTION::FOLLOW_TEMPO_LIVE:
    case OPTION::FOLLOW_TEMPO_MIDI:
    case OPTION::SET_ORBIT_SIDES:
    case OPTION::SET_ORBIT_TURN:
    case OPTION::TONNETZ_PATH:
    case OPTION::STRING_RESONANCE:
    case OPTION::SHOW_PEDAL:
    case OPTION::SHOW_DYNAMICS:
      set(opt, !get(opt));
      break;
    default:
      logW(LL_WARN, "cannot invert option of type", static_cast<int>(opt));
      break;
  }
}

bool optionController::invalid(OPTION opt) {
  switch (opt) {
    case OPTION::SET_HAND_RANGE:
      if (get(OPTION::USE_LSTM)) {
        return true;
      }
      [[fallthrough]];
    case OPTION::HAND_RANGE:
      return !get(OPTION::TRACK_DIVISION_LIVE) && !get(OPTION::TRACK_DIVISION_MIDI);
    case OPTION::USE_LSTM:
      // the classifier splits both live input and single-track files
      return (!get(OPTION::TRACK_DIVISION_LIVE) && !get(OPTION::TRACK_DIVISION_MIDI)) ||
             !ctr.input.lstm_enabled();
    case OPTION::SET_DARKEN_IMAGE:
      [[fallthrough]];
    case OPTION::DARKEN_IMAGE:
      return !ctr.image.exists() && !ctr.open_file.pending();
    case OPTION::SHADOW_DISTANCE:
      return !get(OPTION::SHADOW);
    case OPTION::SHADOW_ANGLE:
      return !get(OPTION::SHADOW);
    case OPTION::PARTICLE:
      return !gl_has_compute();
    case OPTION::GPU_ENCODER:
      return !video_export::has_gpu_encoder();
    case OPTION::LEVEL_CONTROL_R:
      [[fallthrough]];
    case OPTION::LEVEL_CONTROL_G:
      [[fallthrough]];
    case OPTION::LEVEL_CONTROL_B:
      return !get(OPTION::USE_LEVEL_CONTROL);
    case OPTION::LEVEL_BLACK:
    case OPTION::LEVEL_WHITE:
    case OPTION::LEVEL_GAMMA:
    case OPTION::LEVEL_OUT_BLACK:
    case OPTION::LEVEL_OUT_WHITE:
      return !get(OPTION::USE_LEVELS);
    case OPTION::ORBIT_SIDES:
      return !get(OPTION::SET_ORBIT_SIDES);
    case OPTION::ORBIT_TURN:
      return !get(OPTION::SET_ORBIT_TURN);
    default:
      return false;
  }
}

void optionController::set(OPTION opt, int value) {
  if (invalid(opt) || get(opt) == value) {
    return;
  }
  if (apply(opt, value)) {
    update_file(opt);
  }
}

void optionController::load(OPTION opt, int value) { apply(opt, value); }

void optionController::reset_levels() {
  load(OPTION::LEVEL_BLACK, 0);
  load(OPTION::LEVEL_WHITE, 255);
  load(OPTION::LEVEL_GAMMA, 100);
  load(OPTION::LEVEL_OUT_BLACK, 0);
  load(OPTION::LEVEL_OUT_WHITE, 255);
}

bool optionController::apply(OPTION opt, int value) {
  opts[static_cast<int>(opt)] = value;

  switch (opt) {
    case OPTION::TRACK_DIVISION_LIVE:
    case OPTION::TRACK_DIVISION_MIDI:
    case OPTION::SET_HAND_RANGE:
    case OPTION::USE_LSTM:
    case OPTION::SET_CIE_FUNCTION:
    case OPTION::SCALE_VELOCITY:
    case OPTION::SHADOW:
    case OPTION::HAND_RANGE:
    case OPTION::CIE_FUNCTION:
    case OPTION::SHADOW_DISTANCE:
    case OPTION::SHADOW_ANGLE:
    case OPTION::SET_QUANTIZE:
    case OPTION::QUANTIZE_LIVE:
    case OPTION::QUANTIZE_MIDI:
    case OPTION::SMOOTH_EDGES:
    case OPTION::GLOW:
    case OPTION::BAR_GLOW:
    case OPTION::GPU_ENCODER:
    case OPTION::FOLLOW_TEMPO_LIVE:
    case OPTION::FOLLOW_TEMPO_MIDI:
    case OPTION::SET_ORBIT_SIDES:
    case OPTION::ORBIT_SIDES:
    case OPTION::SET_ORBIT_TURN:
    case OPTION::ORBIT_TURN:
    case OPTION::TONNETZ_PATH:
    case OPTION::STRING_RESONANCE:
    case OPTION::SHOW_PEDAL:
    case OPTION::SHOW_DYNAMICS:
      break;
    case OPTION::DYNAMIC_LABEL:
      ctr.optimizeBGColor();
      break;
    case OPTION::PARTICLE:
      ctr.particle.clear();
      break;
    case OPTION::LIMIT_FPS:
      ctr.window.limit_fps(value);
      break;
    case OPTION::SET_DARKEN_IMAGE:
      ctr.setShaderValue("SH_LEVEL", "use_bw", value);
      break;
    case OPTION::DARKEN_IMAGE:
      ctr.setShaderValue("SH_LEVEL", "thr_bw", static_cast<float>(value) / 255);
      break;
    case OPTION::LEVEL_CONTROL_R:
      ctr.setShaderValue("SH_LEVEL", "thr_r", static_cast<float>(value) / 255);
      break;
    case OPTION::LEVEL_CONTROL_G:
      ctr.setShaderValue("SH_LEVEL", "thr_g", static_cast<float>(value) / 255);
      break;
    case OPTION::LEVEL_CONTROL_B:
      ctr.setShaderValue("SH_LEVEL", "thr_b", static_cast<float>(value) / 255);
      break;
    case OPTION::USE_LEVEL_CONTROL:
      ctr.setShaderValue("SH_LEVEL", "use_rgb", value);
      break;
    case OPTION::USE_LEVELS:
      ctr.setShaderValue("SH_LEVEL", "use_levels", value);
      break;
    case OPTION::LEVEL_GAMMA:
      ctr.setShaderValue("SH_LEVEL", "gamma", value / 100.0f);
      break;
    case OPTION::LEVEL_BLACK:
    case OPTION::LEVEL_WHITE:
      ctr.setShaderValue("SH_LEVEL", "levels_in",
                         vec2{get(OPTION::LEVEL_BLACK) / 255.0f, get(OPTION::LEVEL_WHITE) / 255.0f});
      break;
    case OPTION::LEVEL_OUT_BLACK:
    case OPTION::LEVEL_OUT_WHITE:
      ctr.setShaderValue("SH_LEVEL", "levels_out",
                         vec2{get(OPTION::LEVEL_OUT_BLACK) / 255.0f, get(OPTION::LEVEL_OUT_WHITE) / 255.0f});
      break;
    case OPTION::NOW_LINE_USE_OVERLAY:
      ctr.setShaderValue("SH_OVERLAY", "use_line_color", value);
      break;
    default:
      logW(LL_WARN, "cannot modify option of type", static_cast<int>(opt));
      return false;
  }
  return true;
}

void optionController::update_file(OPTION opt) {
  const bool divided = get(OPTION::TRACK_DIVISION_MIDI);
  switch (opt) {
    case OPTION::TRACK_DIVISION_MIDI:
      ctr.divide_tracks();
      break;
    case OPTION::USE_LSTM:
    case OPTION::SET_HAND_RANGE:
      if (divided) {
        ctr.divide_tracks();
      }
      break;
    case OPTION::HAND_RANGE:
      if (divided && get(OPTION::SET_HAND_RANGE) && !get(OPTION::USE_LSTM)) {
        ctr.divide_tracks();
      }
      break;
    case OPTION::FOLLOW_TEMPO_MIDI:
      ctr.reload_file();
      break;
    case OPTION::SHOW_DYNAMICS:
      ctr.getStream().sheetData.drop_page();
      break;
    case OPTION::SET_QUANTIZE:
      ctr.rebuild_sheet();
      break;
    case OPTION::QUANTIZE_MIDI:
      if (get(OPTION::SET_QUANTIZE)) {
        ctr.rebuild_sheet();
      }
      break;
    default:
      break;
  }
}

int optionController::get(OPTION opt) { return opts[static_cast<int>(opt)]; }
