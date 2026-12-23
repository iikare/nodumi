#include <array>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"
#include "wrap.h"

void sheetController::drawTimeSignature(const timeSig& time, int x) {
  // y-coordinate is constant in respect to sheet controller parameters, not a
  // user-callable parameter
  const int y = ctr.barMargin + ctr.barWidth * 2;
  const colorRGB col = ctr.bgSheetNote;

  // for centering
  if constexpr (debug_layout) {
    drawRing({static_cast<float>(x), static_cast<float>(y)}, 0, 2, {255, 0, 0});
  }

  x = x + getTimeWidth(timeSig(time.getTop(), time.getBottom(), 0)) / 2;

  // the given x-coordinate is the spatial center of the time signature
  // the given y-coordinate is the top line of the upper staff

  const auto draw_number = [&](int number, int y_offset) {
    const string digits = std::to_string(number);
    const auto find_symbol = [](char digit) { return SYM_TIME_0 + digit - '0'; };
    const bool narrow = digits.size() > 1 && digits[0] == '1';
    int width = digits.size() > 1 ? 0 : 1;
    for (char digit : digits) {
      width += getGlyphWidth(find_symbol(digit));
    }
    int left = x - (width - (narrow ? time_one_pad : 0)) / 2;
    for (unsigned int i = 0; i < digits.size(); ++i) {
      drawSymbol(find_symbol(digits[i]), fSize, left, y + y_offset, col);
      left += getGlyphWidth(find_symbol(digits[i])) - (i == 0 && narrow ? time_one_pad : 0);
    }
  };

  constexpr int glyph_rise = 48;  // from the middle line of a stave to the top of a digit below it
  for (int stave_y : {0, static_cast<int>(ctr.barSpacing)}) {
    draw_number(time.getTop(), stave_y - glyph_rise - ctr.barWidth * 2);
    draw_number(time.getBottom(), stave_y - glyph_rise);
  }
}

void sheetController::drawKeySignature(const keySig& key, int x, const std::array<int, 2>& clefs) {
  const int y = ctr.barMargin + ctr.barWidth * 2;
  const colorRGB col = ctr.bgSheetNote;

  // for centering
  if constexpr (debug_layout) {
    drawRing({static_cast<float>(x), static_cast<float>(y)}, 0, 2, {255, 0, 0});
  }

  int symbol = SYM_NONE;
  int prevAcc = 0;
  int prevType = SYM_ACC_NATURAL;
  findKeyData(key, symbol, prevAcc, prevType);

  auto drawKeySigPart = [&](const int symbol, const int index, const int prevType) {
    if (index > accMax || index < 0) {
      return;
    }

    int* accHash = const_cast<int*>(flatHash);
    int* accSpacing = const_cast<int*>(flatSpacing);
    int* accY = const_cast<int*>(flatY);

    double posMod = 0;

    switch (symbol) {
      case SYM_ACC_SHARP:
        accHash = const_cast<int*>(sharpHash);
        accSpacing = const_cast<int*>(sharpSpacing);
        accY = const_cast<int*>(sharpY);
        posMod = accHash[index] - 1;
        break;
      case SYM_ACC_FLAT:
        accHash = const_cast<int*>(flatHash);
        accSpacing = const_cast<int*>(flatSpacing);
        accY = const_cast<int*>(flatY);
        posMod = accHash[index] - 1;
        break;
      case SYM_ACC_NATURAL:
        switch (prevType) {
          case SYM_ACC_SHARP:
            accHash = const_cast<int*>(sharpHash);
            accSpacing = const_cast<int*>(sharpSpacing);
            accY = const_cast<int*>(sharpY);
            posMod = accHash[index] - 1;
            break;
          case SYM_ACC_FLAT:
            accHash = const_cast<int*>(flatHash);
            accSpacing = const_cast<int*>(flatSpacing);
            accY = const_cast<int*>(flatY);
            posMod = accHash[index] - 1;
            break;
        }
        break;
    }
    // logQ(getGlyphWidth(symbol) + index*accConstSpacing+accSpacing[index]);

    const int key_x = x + index * accConstSpacing + accSpacing[index];
    // everything sits a line lower in bass clef
    const auto find_y = [&](int stave) {
      return y + posMod * (ctr.barWidth / 2.0f + 0.4) - accY[index] - key_glyph_rise +
             (stave == STAVE_BASS ? ctr.barSpacing : 0) + (clefs[stave] == CLEF_BASS ? ctr.barWidth + 1 : 0);
    };
    const float treble_y = find_y(STAVE_TREBLE);
    drawSymbol(symbol, fSize, key_x, treble_y, col);
    add_obstacle(key_x, key_x + getSymbolWidth(symbol), treble_y + glyph_baseline - find_acc_height(symbol),
                 treble_y + glyph_baseline + find_acc_depth(symbol));
    drawSymbol(symbol, fSize, key_x, find_y(STAVE_BASS), col);
  };

  int drawLimit = symbol == SYM_ACC_NATURAL ? prevAcc : key.getSize();

  for (auto i = 0; i < drawLimit; i++) {
    drawKeySigPart(symbol, i, prevType);
  }
}

int sheetController::getKeyWidth(const keySig& key) {
  int symbol = SYM_NONE;
  int prevAcc = 0;
  int prevType = SYM_ACC_NATURAL;
  findKeyData(key, symbol, prevAcc, prevType);

  // drawLine(x,0,x,ctr.getHeight(),ctr.bgNow);

  int xBound = 0;
  switch (symbol) {
    case SYM_ACC_SHARP:
      xBound += sharpWidths[key.getSize()];
      break;
    case SYM_ACC_FLAT:
      xBound += flatWidths[key.getSize()];
      break;
    case SYM_ACC_NATURAL:
      // adjustments are due to difference in width between the accidental
      // symbols
      switch (prevType) {
        case SYM_ACC_SHARP:
          xBound += sharpWidths[prevAcc] - 3;
          break;
        case SYM_ACC_FLAT:
          xBound += flatWidths[prevAcc] - 1;
          break;
      }
      break;
  }

  // drawLine(x+xBound,0,x+xBound,ctr.getHeight(),ctr.bgSheetNote);

  return xBound;
}

int sheetController::getTimeWidth(const timeSig& time) {
  return max(findTimePartWidth(time.getTop()), findTimePartWidth(time.getBottom()));
}

int sheetController::findTimePartWidth(const int part) {
  const string digits = std::to_string(part);
  int width = digits.size() > 1 && digits[0] == '1' ? -time_one_pad : 0;
  for (char digit : digits) {
    width += timeWidths[digit - '0'];
  }
  return width;
}

void sheetController::findKeyData(const keySig& key, int& symbol, int& prevAcc, int& prevType) {
  symbol = SYM_NONE;
  prevAcc = 0;
  prevType = SYM_NONE;

  if (key.getAcc() == 0) {
    // C major / A minor
    // find number of courtesy accidentals
    symbol = SYM_ACC_NATURAL;
    if (key.getPrev() != nullptr) {
      prevAcc = key.getPrev()->getSize();
    }
    if (prevAcc != 0) {
      prevType = key.getPrev()->isSharp() ? SYM_ACC_SHARP : SYM_ACC_FLAT;
    }
  }
  else if (key.isSharp()) {
    symbol = SYM_ACC_SHARP;
  }
  else {
    symbol = SYM_ACC_FLAT;
  }
}

int sheetController::draw_signatures(const measureController& measure, int x, bool page_start, bool visible) {
  // the last of several in a measure stands for all of them, and a page starts with its key either way
  int width = 0;
  const bool changes = !measure.keySignatures.empty();
  const keySig& key = changes ? measure.keySignatures.back() : measure.currentKey;
  if (key.getAcc() != 0 ? changes || page_start : changes && key.getPrev() != nullptr) {
    if (visible) {
      drawKeySignature(key, x, measure.clefs);
    }
    width += getKeyWidth(key) + sigSpacing;
  }
  if (!measure.timeSignatures.empty()) {
    const timeSig& time = measure.timeSignatures.back();
    if (visible) {
      drawTimeSignature(time, x + width);
    }
    width += getTimeWidth(time) + sigSpacing;
  }
  return width;
}
