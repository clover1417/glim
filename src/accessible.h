#pragma once
#include "reader.h"
#include <functional>
namespace glim {
// Asks the application under the pointer for its text over AT-SPI, the protocol screen
// readers use. The text is exact where an application offers it. Used on one thread.
class Accessible {
    struct Session;
    std::unique_ptr<Session> session;

  public:
    struct Reading {
        Block block;
        bool secret = false; // A password field: nothing may be read here.
    };
    // An application gets this many milliseconds to hand over its text.
    explicit Accessible(int patience = 150);
    ~Accessible();
    // Tells whether the picture can show a word where the application places it.
    using Check = std::function<bool(const Token&)>;
    // Asks the desktop to let applications share their text. Returns true if that was off.
    // Applications that are already open notice it the next time they start.
    bool enable();
    Reading read(const Frame& frame, const Check& shown);
};
} // namespace glim
