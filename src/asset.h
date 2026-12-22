#pragma once

#include <string>

#include "build_target.h"
#include "enum.h"
#include "log.h"
#include "uniform.h"

using std::string;

#define NAME(v) #v

class asset {
 public:
  asset(ASSET a, const char* b, unsigned char* data, unsigned int dataLen) {
    assetType = a;
    assetName = b;
    this->data = data;
    this->dataLen = dataLen;
  }
  // sources are empty for stages the shader doesn't have
  asset(ASSET a, string b, const char* vertex, const char* fragment, const char* compute,
        vector<uniform> uniforms) {
    assetType = a;
    assetName = b;
    dataVS = vertex;
    dataFS = fragment;
    dataCS = compute;
    shaderUniforms = uniforms;
  }

  ASSET assetType;
  string assetName;
  const char* dataVS = "";
  const char* dataFS = "";
  const char* dataCS = "";
  unsigned char* data;
  unsigned int dataLen;
  vector<uniform> shaderUniforms = {};
};
