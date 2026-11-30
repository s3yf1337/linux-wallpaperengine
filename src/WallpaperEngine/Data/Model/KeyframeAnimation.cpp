#include "KeyframeAnimation.h"

#include <algorithm>
#include <cmath>

using namespace WallpaperEngine::Data::Model;

namespace {
double cubic (const double p0, const double p1, const double p2, const double p3, const double s) {
    const double r = 1.0 - s;
    return r * r * r * p0 + 3.0 * r * r * s * p1 + 3.0 * r * s * s * p2 + s * s * s * p3;
}

/**
 * Value between two keys: a cubic Bezier curve over (time, value). Disabled handles lie on their key, which makes
 * that side of the curve linear.
 */
float segment (const KeyframeAnimation::Keyframe& a, const KeyframeAnimation::Keyframe& b, const float frame) {
    const float gap = b.frame - a.frame;

    if (gap <= 0.0f) {
	return b.value;
    }

    const double t = std::clamp ((frame - a.frame) / gap, 0.0f, 1.0f);
    // time of both control points as a share of the segment; kept inside it so the curve can't run backwards
    const double x1 = a.front.enabled ? std::clamp (a.front.x, 0.0f, 1.0f) : 0.0f;
    const double x2 = b.back.enabled ? 1.0f + std::clamp (b.back.x, -1.0f, 0.0f) : 1.0f;
    const double y1 = a.value + (a.front.enabled ? a.front.y : 0.0f);
    const double y2 = b.value + (b.back.enabled ? b.back.y : 0.0f);

    // the curve's time grows monotonically, so bisection finds the curve parameter for t; in double, because with
    // fully extended handles the time curve is flat in the middle and float can't place the parameter there
    double low = 0.0, high = 1.0;

    for (int i = 0; i < 32; i++) {
	const double mid = (low + high) * 0.5;
	(cubic (0.0, x1, x2, 1.0, mid) < t ? low : high) = mid;
    }

    return static_cast<float> (cubic (a.value, y1, y2, b.value, (low + high) * 0.5));
}

KeyframeAnimation::Keyframe shifted (KeyframeAnimation::Keyframe key, const float frames) {
    key.frame += frames;
    return key;
}
} // namespace

float KeyframeAnimation::frameAt (const float seconds) const {
    const float frame = std::max (seconds, 0.0f) * this->fps;

    if (this->length <= 0.0f) {
	return frame;
    }

    switch (this->mode) {
	case Mode::Loop:
	    return std::fmod (frame, this->length);
	case Mode::Mirror:
	    {
		const float position = std::fmod (frame, 2.0f * this->length);
		return position <= this->length ? position : 2.0f * this->length - position;
	    }
	case Mode::Single:
	default:
	    return std::min (frame, this->length);
    }
}

float KeyframeAnimation::sampleChannel (const std::vector<Keyframe>& keys, const float frame) const {
    const bool wrap = this->mode == Mode::Loop && this->wrapLoop && this->length > 0.0f;

    if (keys.size () == 1) {
	return keys.front ().value;
    }

    if (frame < keys.front ().frame) {
	return wrap ? segment (shifted (keys.back (), -this->length), keys.front (), frame) : keys.front ().value;
    }

    if (frame >= keys.back ().frame) {
	return wrap ? segment (keys.back (), shifted (keys.front (), this->length), frame) : keys.back ().value;
    }

    const auto next = std::ranges::upper_bound (keys, frame, {}, &Keyframe::frame);

    return segment (*std::prev (next), *next, frame);
}

glm::vec4 KeyframeAnimation::sample (const float seconds, glm::vec4 current) const {
    const float frame = this->frameAt (seconds);

    for (int component = 0; component < 4; component++) {
	if (!this->channels[component].empty ()) {
	    current[component] = this->sampleChannel (this->channels[component], frame);
	}
    }

    return current;
}
