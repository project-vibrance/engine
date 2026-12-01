// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/media/session.h>

class MacMediaSession
{
public:
    MacMediaSession();
    ~MacMediaSession();
    bool refresh(MediaSessionSnapshot& snapshot);
    float player_gain() const;
    bool send(MediaSessionCommand command);
    bool seek(std::int64_t milliseconds);

private:
    struct State;
    std::unique_ptr<State> state;
};
