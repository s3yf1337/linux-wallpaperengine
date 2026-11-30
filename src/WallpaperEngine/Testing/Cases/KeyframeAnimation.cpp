#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/KeyframeAnimation.h"
#include "WallpaperEngine/Data/Parsers/DynamicValueParser.h"

using Catch::Approx;
using WallpaperEngine::Data::JSON::JSON;
using WallpaperEngine::Data::Model::DynamicValue;
using WallpaperEngine::Data::Model::KeyframeAnimation;
using WallpaperEngine::Data::Parsers::DynamicValueParser;

namespace {
// 30 frames per second, keys at frame 0 (value 0) and frame 30 (value 1), linear
KeyframeAnimation linear (const KeyframeAnimation::Mode mode, const float length) {
    KeyframeAnimation animation;
    animation.length = length;
    animation.mode = mode;
    animation.channels[0] = { { .frame = 0.0f, .value = 0.0f }, { .frame = 30.0f, .value = 1.0f } };
    return animation;
}
} // namespace

TEST_CASE ("Linear keys interpolate and hold the last value in single mode") {
    const auto animation = linear (KeyframeAnimation::Mode::Single, 30.0f);

    CHECK (animation.sample (0.0f, {}).x == Approx (0.0f).margin (1e-6));
    CHECK (animation.sample (0.5f, {}).x == Approx (0.5f).margin (1e-4));
    CHECK (animation.sample (5.0f, {}).x == Approx (1.0f));
}

TEST_CASE ("Loop restarts the timeline, mirror plays it backwards") {
    const auto loop = linear (KeyframeAnimation::Mode::Loop, 30.0f);
    const auto mirror = linear (KeyframeAnimation::Mode::Mirror, 30.0f);

    CHECK (loop.sample (1.25f, {}).x == Approx (0.25f).margin (1e-4));
    CHECK (mirror.sample (1.25f, {}).x == Approx (0.75f).margin (1e-4));
}

TEST_CASE ("Wraploop blends the last key into the first") {
    auto animation = linear (KeyframeAnimation::Mode::Loop, 60.0f);
    animation.wrapLoop = true;

    // frame 45: halfway from the last key (frame 30, value 1) to the first one again (frame 60, value 0)
    CHECK (animation.sample (1.5f, {}).x == Approx (0.5f).margin (1e-4));
}

TEST_CASE ("Enabled flat handles ease in and out") {
    auto animation = linear (KeyframeAnimation::Mode::Single, 30.0f);
    animation.channels[0][0].front = { .x = 1.0f, .y = 0.0f, .enabled = true };
    animation.channels[0][1].back = { .x = -1.0f, .y = 0.0f, .enabled = true };

    const float early = animation.sample (0.1f, {}).x;

    CHECK (early < 0.1f);
    CHECK (animation.sample (0.5f, {}).x == Approx (0.5f).margin (1e-4));
}

TEST_CASE ("Components without keys keep their value") {
    const auto animation = linear (KeyframeAnimation::Mode::Single, 30.0f);

    CHECK (animation.sample (0.5f, { 9.0f, 2.0f, 3.0f, 4.0f }).y == Approx (2.0f));
}

TEST_CASE ("Parsed animations move their value every frame") {
    const JSON data = JSON::parse (R"({
	"value": 1,
	"animation": {
	    "c0": [ { "frame": 0, "value": 1 }, { "frame": 30, "value": 0 } ],
	    "options": { "fps": 30, "length": 30, "mode": "single", "wraploop": null }
	}
    })");

    const auto value = DynamicValueParser::parse (data, {}, false);

    DynamicValue::advanceAnimations (10.0f);
    CHECK (value->getFloat () == Approx (1.0f));
    DynamicValue::advanceAnimations (10.5f);
    CHECK (value->getFloat () == Approx (0.5f).margin (1e-4));
    DynamicValue::advanceAnimations (12.0f);
    CHECK (value->getFloat () == Approx (0.0f));
}
