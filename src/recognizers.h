#pragma once
#include "dialogue.h"
#include <QCache>
#include <QThreadPool>
#include <functional>
#include <memory>
#include <vector>
namespace tesseract {
class TessBaseAPI;
}
namespace glim {
// Tesseract engines that share the pieces of one paragraph. One engine uses one core.
class Recognizers {
    std::vector<std::unique_ptr<tesseract::TessBaseAPI>> engines;
    QThreadPool pool;

  public:
    // Unambiguous document strips, keyed by the exact pixels before scaling.
    QCache<QByteArray, QVector<Token>> lines{96};
    Recognizers();
    ~Recognizers();
    bool available() const {
        return !engines.empty();
    }
    tesseract::TessBaseAPI& first() {
        return *engines.front();
    }
    // Tesseract starts threads of its own for every line, which takes longer than one thread needs.
    // The setting belongs to the calling thread.
    static void useOneThread();
    // Calls job for every index below count and returns when all calls are done.
    void share(int count, const std::function<void(tesseract::TessBaseAPI&, int)>& job);
};
} // namespace glim
