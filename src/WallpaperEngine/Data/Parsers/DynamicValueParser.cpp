#include "DynamicValueParser.h"

#include "UserSettingParser.h"
#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/KeyframeAnimation.h"

#include <algorithm>

using namespace WallpaperEngine::Data::Parsers;
using WallpaperEngine::Data::Model::KeyframeAnimation;

namespace {
// Workshop files leave fields out or set them to null, so every field is checked before it is read
float number (const json& data, const char* key, const float fallback) {
    const auto it = data.find (key);
    return it != data.end () && it->is_number () ? it->get<float> () : fallback;
}

KeyframeAnimation::Handle parseHandle (const json& key, const char* side) {
    const auto it = key.find (side);

    if (it == key.end () || !it->is_object ()) {
	return {};
    }

    const auto enabled = it->find ("enabled");

    return {
	.x = number (*it, "x", 0.0f),
	.y = number (*it, "y", 0.0f),
	.enabled = enabled != it->end () && enabled->is_boolean () && enabled->get<bool> (),
    };
}

/**
 * @return The timeline animation in an "animation" block, or nothing if it has no keys
 */
std::shared_ptr<const KeyframeAnimation> parseAnimation (const json& data) {
    auto result = std::make_shared<KeyframeAnimation> ();
    bool hasKeys = false;

    for (size_t component = 0; component < result->channels.size (); component++) {
	const auto channel = data.find ("c" + std::to_string (component));

	if (channel == data.end () || !channel->is_array ()) {
	    continue;
	}

	auto& keys = result->channels[component];

	for (const auto& key : *channel) {
	    if (key.is_object ()) {
		keys.push_back (
		    {
			.frame = number (key, "frame", 0.0f),
			.value = number (key, "value", 0.0f),
			.back = parseHandle (key, "back"),
			.front = parseHandle (key, "front"),
		    }
		);
	    }
	}

	std::ranges::sort (keys, {}, &KeyframeAnimation::Keyframe::frame);
	hasKeys |= !keys.empty ();
    }

    if (!hasKeys) {
	return nullptr;
    }

    if (const auto options = data.find ("options"); options != data.end () && options->is_object ()) {
	const auto mode = options->find ("mode");
	const auto wrapLoop = options->find ("wraploop");
	const std::string modeName = mode != options->end () && mode->is_string () ? mode->get<std::string> () : "";

	result->fps = std::max (number (*options, "fps", result->fps), 1.0f);
	result->length = std::max (number (*options, "length", 0.0f), 0.0f);
	result->mode = modeName == "loop" ? KeyframeAnimation::Mode::Loop
	    : modeName == "mirror"        ? KeyframeAnimation::Mode::Mirror
					  : KeyframeAnimation::Mode::Single;
	result->wrapLoop = wrapLoop != options->end () && wrapLoop->is_boolean () && wrapLoop->get<bool> ();
    }

    return result;
}
} // namespace

DynamicValueUniquePtr DynamicValueParser::parse (const json& data, const Properties& properties, bool expectColor) {
    auto value = std::make_unique<DynamicValue> ();
    auto valueIt = data;
    std::optional<std::string> scriptSource = std::nullopt;
    std::optional<json> scriptPropsJson = std::nullopt;

    if (data.is_object ()) {
	const auto user = data.optional ("user");
	const auto script = data.optional ("script");
	valueIt = data.require ("value", "User setting must have a value");

	if (script.has_value () && !script->is_null ()) {
	    scriptSource = script->get<std::string> ();
	    scriptPropsJson = data.optional ("scriptproperties");
	}
    }

    // actual value parsing
    if (valueIt.is_string ()) {
	if (expectColor) {
	    value->update (Builders::ColorBuilder::parse (valueIt), DynamicValue::UpdateSource::Initialization);
	} else {
	    std::string str = valueIt;
	    int size = Builders::VectorBuilder::preparseSize (str);

	    if (size == 1) {
		// scalar? text value?
		std::size_t parsed = 0;
		try {
		    float f = std::stof (str, &parsed);

		    if (parsed == str.size ()) {
			value->update (f, DynamicValue::UpdateSource::Initialization);
		    } else {
			value->update (str, DynamicValue::UpdateSource::Initialization);
		    }
		} catch (const std::exception&) {
		    value->update (str, DynamicValue::UpdateSource::Initialization);
		}
	    } else if (size == 2) {
		value->update (static_cast<glm::vec2> (valueIt), DynamicValue::UpdateSource::Initialization);
	    } else if (size == 3) {
		value->update (static_cast<glm::vec3> (valueIt), DynamicValue::UpdateSource::Initialization);
	    } else {
		value->update (static_cast<glm::vec4> (valueIt), DynamicValue::UpdateSource::Initialization);
	    }
	}
    } else if (valueIt.is_number_integer ()) {
	value->update (valueIt.get<int> (), DynamicValue::UpdateSource::Initialization);
    } else if (valueIt.is_number_float ()) {
	value->update (valueIt.get<float> (), DynamicValue::UpdateSource::Initialization);
    } else if (valueIt.is_boolean ()) {
	value->update (valueIt.get<bool> (), DynamicValue::UpdateSource::Initialization);
    } else if (valueIt.is_null ()) {
	// null value with no connection to property
	value->update (DynamicValue::UpdateSource::Initialization);
    }

    if (data.is_object ()) {
	if (const auto animation = data.find ("animation"); animation != data.end () && animation->is_object ()) {
	    value->setAnimation (parseAnimation (*animation));
	}
    }

    if (scriptSource.has_value ()) {
	std::map<std::string, UserSettingUniquePtr> scriptProps;

	if (scriptPropsJson.has_value () && scriptPropsJson->is_object ()) {
	    for (const auto& [key, propData] : scriptPropsJson->items ()) {
		scriptProps[key] = UserSettingParser::parse (propData, properties);
	    }
	}

	value->setProperties (std::move (scriptProps));
	value->setScriptSource (scriptSource.value ());
    }

    return value;
}