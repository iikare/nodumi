#include "define.h"
#include "enum.h"
#include "sheetctr.h"

int sheetController::getGlyphWidth(int codepoint, int size) {
  return ctr.getFont("LELAND", size).get_glyph(codepoint).width;
}

int sheetController::getSymbolWidth(const int symbol) {
  switch (symbol) {
    case SYM_HEAD_WHOLE:
      return 15;
    case SYM_HEAD_HALF:
      return 13;
    case SYM_HEAD_STD:
      return 13;
    case SYM_FLAG_8U:
      return 12;
    case SYM_FLAG_8D:
      return 13;
    case SYM_FLAG_16U:
      return 11;
    case SYM_FLAG_16D:
      return 13;
    case SYM_FLAG_32U:
      return 11;
    case SYM_FLAG_32D:
      return 13;
    case SYM_FLAG_64U:
      return 11;
    case SYM_FLAG_64D:
      return 13;
    case SYM_ACC_FLAT:
      return 8;
    case SYM_ACC_NATURAL:
      return 7;
    case SYM_ACC_SHARP:
      return 10;
    case SYM_ACC_DSHARP:
      return 11;
    case SYM_ACC_DFLAT:
      return 15;
    case SYM_DOT:
      return 4;
    case SYM_REST_WHOLE:
      return 18;
    case SYM_REST_HALF:
      return 13;
    case SYM_REST_4:
      return 9;
    case SYM_REST_8:
      return 11;
    case SYM_REST_16:
      return 13;
    case SYM_REST_32:
      return 15;
    case SYM_REST_64:
      return 17;
    default:
      logQ("invalid symbol:", symbol);
      break;
  }

  return -1;
}

int sheetController::getSymbolWidth(const int flagType, const int dir) {
  switch (flagType) {
    case FLAGTYPE_STEM:
      return stemWidth;
    case FLAGTYPE_8:
      switch (dir) {
        case FLAG_UP:
          return getSymbolWidth(SYM_FLAG_8U);
        case FLAG_DOWN:
          return getSymbolWidth(SYM_FLAG_8D);
      }
      break;
    case FLAGTYPE_16:
      switch (dir) {
        case FLAG_UP:
          return getSymbolWidth(SYM_FLAG_16U);
        case FLAG_DOWN:
          return getSymbolWidth(SYM_FLAG_16D);
      }
      break;
    case FLAGTYPE_32:
      switch (dir) {
        case FLAG_UP:
          return getSymbolWidth(SYM_FLAG_32U);
        case FLAG_DOWN:
          return getSymbolWidth(SYM_FLAG_32D);
      }
      break;
    case FLAGTYPE_64:
      switch (dir) {
        case FLAG_UP:
          return getSymbolWidth(SYM_FLAG_64U);
        case FLAG_DOWN:
          return getSymbolWidth(SYM_FLAG_64D);
      }
      break;
    case FLAGTYPE_NONE:
      return 0;
  }

  return -1;
}

int sheetController::getAccType(const int accType) {
  switch (accType) {
    case ACC_FLAT:
      return SYM_ACC_FLAT;
    case ACC_SHARP:
      return SYM_ACC_SHARP;
    case ACC_NATURAL:
      return SYM_ACC_NATURAL;
    case ACC_DSHARP:
      return SYM_ACC_DSHARP;
    case ACC_DFLAT:
      return SYM_ACC_DFLAT;
    default:
      return 0;
  }
}

int sheetController::find_acc_height(const int symbol) {
  switch (symbol) {
    case SYM_ACC_FLAT:
    case SYM_ACC_DFLAT:
      return 18;
    case SYM_ACC_DSHARP:
      return 6;
    default:
      return 13;
  }
}

int sheetController::find_acc_depth(const int symbol) {
  switch (symbol) {
    case SYM_ACC_FLAT:
    case SYM_ACC_DFLAT:
      return 7;
    case SYM_ACC_DSHARP:
      return 6;
    default:
      return 13;
  }
}

int sheetController::get_rest_symbol(const int noteType) {
  switch (noteType) {
    case NOTE_WHOLE:
      return SYM_REST_WHOLE;
    case NOTE_HALF:
      return SYM_REST_HALF;
    case NOTE_QUARTER_DOT:
    case NOTE_QUARTER:
      return SYM_REST_4;
    case NOTE_8:
      return SYM_REST_8;
    case NOTE_16:
      return SYM_REST_16;
    case NOTE_32:
      return SYM_REST_32;
    default:
      return SYM_REST_64;
  }
}

int sheetController::getSymbolType(const int noteType) {
  switch (noteType) {
    case NOTE_LARGE:
    case NOTE_WHOLE_DOT:
    case NOTE_WHOLE:
      return SYM_HEAD_WHOLE;
    case NOTE_HALF_DOT:
    case NOTE_HALF:
      return SYM_HEAD_HALF;
    case NOTE_QUARTER_DOT:
    case NOTE_QUARTER:
    case NOTE_8_DOT:
    case NOTE_8:
    case NOTE_16_DOT:
    case NOTE_16:
    case NOTE_32:
    case NOTE_64:
      return SYM_HEAD_STD;
    default:
      logQ("invalid note type:", noteType);
      break;
  }

  return -1;
}
