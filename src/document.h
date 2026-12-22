#pragma once
#include "reader.h"
namespace glim {
// Reads flat interface and document text. Tesseract finds the lines, so columns,
// icons and buttons stay apart. Only the paragraph under the pointer is recognized.
Block readDocument(tesseract::TessBaseAPI& api, const Frame& frame);
} // namespace glim
