#pragma once
#include "reader.h"
#include "recognizers.h"
namespace glim {
// Reads flat interface and document text. Tesseract finds the lines, so columns,
// icons and buttons stay apart. Only the paragraph under the pointer is recognized.
Block readDocument(Recognizers& recognizers, const Frame& frame);
// Whether the pixels under an application's word can plausibly show that word.
bool shows(tesseract::TessBaseAPI& api, const Frame& frame, const Token& word);
} // namespace glim
