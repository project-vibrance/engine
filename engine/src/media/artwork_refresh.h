#pragma once

#include <algorithm>
#include <chrono>

namespace vibrance::media
{
class ArtworkRefresh
{
public:
    using TimePoint = std::chrono::steady_clock::time_point;

    void request(TimePoint now, bool newTrack = false)
    {
        nextRead = newTrack ? now : std::max(now, earliestRead);
        delay = std::chrono::seconds(1);
    }

    bool take(TimePoint now)
    {
        using namespace std::chrono_literals;
        if (delay == 0s || now < nextRead) return false;
        earliestRead = now + 1s;
        nextRead = now + delay;
        delay = delay < 16s ? delay * 2 : 0s;
        return true;
    }

private:
    TimePoint earliestRead {};
    TimePoint nextRead {};
    std::chrono::seconds delay {};
};
}
