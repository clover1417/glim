#include "accessible.h"
#include <QElapsedTimer>
#include <QHash>
#include <uiautomation.h>
#include <wrl/client.h>
namespace glim {
namespace {
using Microsoft::WRL::ComPtr;
constexpr int retryAfter = 20000, around = 80;
QVector<QRect> boxesOf(IUIAutomationTextRange& range, QPoint corner) {
    SAFEARRAY* list = nullptr;
    QVector<QRect> boxes;
    double* numbers = nullptr;
    LONG last = -1;
    if (FAILED(range.GetBoundingRectangles(&list)) || !list)
        return boxes;
    if (SUCCEEDED(SafeArrayGetUBound(list, 1, &last)) &&
        SUCCEEDED(SafeArrayAccessData(list, reinterpret_cast<void**>(&numbers)))) {
        for (LONG i = 0; i + 3 <= last; i += 4)
            boxes << QRectF(numbers[i], numbers[i + 1], numbers[i + 2], numbers[i + 3])
                         .toRect()
                         .translated(-corner);
        SafeArrayUnaccessData(list);
    }
    SafeArrayDestroy(list);
    return boxes;
}
QString textOf(IUIAutomationTextRange& range) {
    BSTR text = nullptr;
    if (FAILED(range.GetText(200, &text)) || !text)
        return {};
    const auto result = QString::fromWCharArray(text, SysStringLen(text));
    SysFreeString(text);
    return result;
}
} // namespace
struct Accessible::Session {
    const int patience;
    explicit Session(int patience) : patience(patience) {}
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationTreeWalker> tree;
    QHash<int, qint64> silent;
    QElapsedTimer clock;
    bool started = false;
    bool start() {
        if (!std::exchange(started, true)) {
            clock.start();
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                             IID_PPV_ARGS(&automation));
            if (automation)
                automation->get_RawViewWalker(&tree);
        }
        return tree != nullptr;
    }
    // The text around a point. An element without text belongs to a document that has it.
    ComPtr<IUIAutomationTextRange> text(ComPtr<IUIAutomationElement> element, POINT point) const {
        ComPtr<IUIAutomationTextRange> range;
        for (int depth = 0; element && depth < 16; ++depth) {
            ComPtr<IUIAutomationTextPattern> pattern;
            element->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&pattern));
            if (pattern && SUCCEEDED(pattern->RangeFromPoint(point, &range)) && range)
                break;
            ComPtr<IUIAutomationElement> parent;
            tree->GetParentElement(element.Get(), &parent);
            element = parent;
        }
        return range;
    }
};
Accessible::Accessible(int patience) : session(std::make_unique<Session>(patience)) {}
Accessible::~Accessible() = default;
// Windows shares the text of applications without being asked.
bool Accessible::enable() {
    return false;
}
Accessible::Reading Accessible::read(const Frame& f, const Check& shown) {
    auto& s = *session;
    if (f.surface.pid <= 0 || !s.start() || s.clock.elapsed() < s.silent.value(f.surface.pid, -1))
        return {};
    auto silence = [&]() -> Reading {
        s.silent[f.surface.pid] = s.clock.elapsed() + retryAfter;
        return {};
    };
    QElapsedTimer spent;
    spent.start();
    const auto corner = f.surface.frame.topLeft(), at = corner + f.point;
    const POINT point{at.x(), at.y()};
    ComPtr<IUIAutomationElement> element;
    if (FAILED(s.automation->ElementFromPoint(point, &element)) || !element)
        return silence();
    BOOL secret = FALSE;
    element->get_CurrentIsPassword(&secret);
    if (secret)
        return {{}, true};
    const auto here = s.text(element, point);
    ComPtr<IUIAutomationTextRange> paragraph, word;
    if (!here || FAILED(here->Clone(&paragraph)) || FAILED(here->Clone(&word)))
        return silence();
    paragraph->ExpandToEnclosingUnit(TextUnit_Paragraph);
    word->ExpandToEnclosingUnit(TextUnit_Word);
    int moved = 0, order = 0;
    word->Move(TextUnit_Word, -around, &moved);
    word->CompareEndpoints(TextPatternRangeEndpoint_Start, paragraph.Get(),
                           TextPatternRangeEndpoint_Start, &order);
    if (order < 0) {
        paragraph->Clone(&word);
        word->MoveEndpointByRange(TextPatternRangeEndpoint_End, word.Get(),
                                  TextPatternRangeEndpoint_Start);
        word->ExpandToEnclosingUnit(TextUnit_Word);
    }
    Reading reading;
    Token token;
    auto finish = [&] {
        if (!token.text.isEmpty())
            reading.block.append(token);
        token = {};
    };
    for (int i = 0; i < 2 * around; ++i) {
        word->CompareEndpoints(TextPatternRangeEndpoint_Start, paragraph.Get(),
                               TextPatternRangeEndpoint_End, &order);
        if (order >= 0)
            break;
        // Reading the picture is faster than a slow application.
        if (spent.elapsed() > s.patience)
            return silence();
        const auto text = textOf(*word.Get());
        const auto piece = text.trimmed();
        if (!piece.isEmpty()) {
            if (text.front().isSpace())
                finish();
            token.text += piece;
            for (const auto& box : boxesOf(*word.Get(), corner)) {
                if (token.box.isEmpty() ||
                    std::abs(token.box.center().y() - box.center().y()) < box.height() / 2)
                    token.box |= box;
                else
                    token.continuation |= box;
            }
        }
        if (piece.isEmpty() || text.back().isSpace())
            finish();
        if (FAILED(word->Move(TextUnit_Word, 1, &moved)) || !moved)
            break;
    }
    finish();
    const int hit = reading.block.indexAt(f.point);
    if (hit < 0 || !shown(reading.block.words[hit]))
        return {};
    reading.block.quality = 100;
    reading.block.exact = true;
    return reading;
}
} // namespace glim
