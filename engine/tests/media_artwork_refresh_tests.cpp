#include "../src/media/artwork_refresh.h"

#include <iostream>

int main()
{
    using namespace std::chrono_literals;
    using vibrance::media::ArtworkRefresh;
    const ArtworkRefresh::TimePoint start {};
    int failures = 0;
    const auto expect = [&](bool condition, const char* message) {
        if (!condition) { std::cerr << message << '\n'; ++failures; }
    };

    ArtworkRefresh refresh;
    expect(!refresh.take(start), "Idle sessions must not read artwork");
    refresh.request(start, true);
    expect(refresh.take(start), "A new track must read artwork immediately");
    expect(!refresh.take(start + 500ms), "Playback samples must not re-read artwork between retries");
    for (const auto delay : {1s, 3s, 7s, 15s})
        expect(refresh.take(start + delay), "Delayed artwork must be rechecked even without a metadata event");
    expect(!refresh.take(start + 1h), "Unchanged tracks must stop reading artwork after the retry window");

    const auto metadataChanged = start + 20s;
    refresh.request(metadataChanged);
    expect(refresh.take(metadataChanged), "A metadata event must recheck artwork even when track text is unchanged");
    refresh.request(metadataChanged + 100ms);
    expect(!refresh.take(metadataChanged + 100ms), "Metadata events must share the minimum interval between reads");
    refresh.request(metadataChanged + 200ms, true);
    expect(refresh.take(metadataChanged + 200ms), "A track switch must bypass the previous track's cooldown");
    return failures ? 1 : 0;
}
