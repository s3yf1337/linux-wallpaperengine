#pragma once

#include <array>
#include <glm/vec4.hpp>
#include <vector>

namespace WallpaperEngine::Data::Model {
/**
 * A timeline ("keyframe") animation of a value, as Wallpaper Engine stores it next to the static value:
 * one curve per component (c0..c3) over a timeline of a fixed number of frames.
 */
struct KeyframeAnimation {
    enum class Mode { Single, Loop, Mirror };

    struct Handle {
	/** Time offset as a share of the segment towards the neighbouring key (0..1) */
	float x = 0.0f;
	/** Value offset in the value's own units */
	float y = 0.0f;
	bool enabled = false;
    };

    struct Keyframe {
	float frame = 0.0f;
	float value = 0.0f;
	/** Handle towards the previous key */
	Handle back;
	/** Handle towards the next key */
	Handle front;
    };

    /** Keys per component, sorted by frame; components without keys keep their value */
    std::array<std::vector<Keyframe>, 4> channels;
    float fps = 30.0f;
    /** Length of the timeline in frames */
    float length = 0.0f;
    Mode mode = Mode::Single;
    /** In loop mode, the last key also blends into the first one */
    bool wrapLoop = false;

    /**
     * @param seconds Time since the animation started
     * @param current The value's current components, kept where a component has no keys
     *
     * @return The animated components
     */
    [[nodiscard]] glm::vec4 sample (float seconds, glm::vec4 current) const;

private:
    /** Position on the timeline, in frames, after applying the mode */
    [[nodiscard]] float frameAt (float seconds) const;
    [[nodiscard]] float sampleChannel (const std::vector<Keyframe>& keys, float frame) const;
};
} // namespace WallpaperEngine::Data::Model
