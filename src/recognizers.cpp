#include "recognizers.h"
#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <algorithm>
#include <atomic>
#include <latch>
#ifdef _OPENMP
#include <omp.h>
#endif
#include <tesseract/baseapi.h>

namespace glim {
Recognizers::Recognizers() {
    const auto dir = QCoreApplication::applicationDirPath();
    const auto path =
        QFile::encodeName(QFile::exists(dir + "/eng.traineddata") ? dir : dir + "/../share/glim");
    const int count = std::clamp(QThread::idealThreadCount() / 2, 1, 4);
    pool.setMaxThreadCount(count);
    pool.setExpiryTimeout(-1);
    std::vector<std::unique_ptr<tesseract::TessBaseAPI>> loaded(count);
    std::latch ready(count);
    for (auto& engine : loaded)
        pool.start([&] {
            auto api = std::make_unique<tesseract::TessBaseAPI>();
            if (!api->Init(path.constData(), "eng", tesseract::OEM_LSTM_ONLY)) {
                api->SetPageSegMode(tesseract::PSM_SINGLE_LINE);
                api->SetVariable("debug_file", QFile::encodeName(QProcess::nullDevice()).constData());
                engine = std::move(api);
            }
            ready.count_down();
        });
    ready.wait();
    std::erase(loaded, nullptr);
    engines = std::move(loaded);
}
Recognizers::~Recognizers() = default;

void Recognizers::useOneThread() {
#ifdef _OPENMP
    omp_set_max_active_levels(0);
#endif
}
void Recognizers::share(int count, const std::function<void(tesseract::TessBaseAPI&, int)>& job) {
    const int workers = std::min<int>(count, int(engines.size()));
    std::atomic<int> next = 0;
    auto work = [&](tesseract::TessBaseAPI& api) {
        useOneThread();
        for (int i; (i = next++) < count;)
            job(api, i);
    };
    std::latch done(std::max(0, workers - 1));
    for (int i = 1; i < workers; ++i)
        pool.start([&, i] {
            work(*engines[i]);
            done.count_down();
        });
    if (workers > 0)
        work(*engines.front());
    done.wait();
}
} // namespace glim
