#pragma once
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
    Recognizers();
    ~Recognizers();
    bool available() const {
        return !engines.empty();
    }
    tesseract::TessBaseAPI& first() {
        return *engines.front();
    }
    // Calls job for every index below count and returns when all calls are done.
    void share(int count, const std::function<void(tesseract::TessBaseAPI&, int)>& job);
};
} // namespace glim
