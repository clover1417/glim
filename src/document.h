#pragma once
#include "reader.h"
#include "recognizers.h"
namespace glim {
struct OcrLine {
    QVector<Token> words;
    bool onDivider = false;
};
OcrLine readLine(tesseract::TessBaseAPI& api, const QImage& image, QRect area, int factor, int x,
                 int pad = 0);
// A horizontal rule or the edge of a background behind a row of text.
bool rowBoundary(const QImage& image, QRect first, QRect second);
// Reads flat interface and document text. Tesseract finds the lines, so columns,
// icons and buttons stay apart. Only the paragraph under the pointer is recognized.
Block readDocument(Recognizers& recognizers, const Frame& frame);
// Whether the pixels under an application's word can plausibly show that word.
bool shows(tesseract::TessBaseAPI& api, const Frame& frame, const Token& word);
} // namespace glim
