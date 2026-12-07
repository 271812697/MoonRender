#include "feature/HelixMode.h"

namespace MOON
{
	const std::vector<HelixMode>& HelixModes()
	{
		static const std::vector<HelixMode> modes = {
			HelixMode::PitchHeightAngle,
			HelixMode::PitchTurnsAngle,
			HelixMode::HeightTurnsAngle,
			HelixMode::HeightTurnsGrowth };
		return modes;
	}

	const char* HelixModeName(HelixMode p_mode)
	{
		// The names are the ones FreeCAD's helix mode enum carries, which is what a document
		// stores.
		switch (p_mode) {
		case HelixMode::PitchHeightAngle: return "pitch_height_angle";
		case HelixMode::PitchTurnsAngle: return "pitch_turns_angle";
		case HelixMode::HeightTurnsAngle: return "height_turns_angle";
		case HelixMode::HeightTurnsGrowth: return "height_turns_growth";
		}
		return "pitch_height_angle";
	}

	const char* HelixModeLabel(HelixMode p_mode)
	{
		// What the panel shows for them: which three fields are the ones being given.
		switch (p_mode) {
		case HelixMode::PitchHeightAngle: return "Pitch, height, angle";
		case HelixMode::PitchTurnsAngle: return "Pitch, turns, angle";
		case HelixMode::HeightTurnsAngle: return "Height, turns, angle";
		case HelixMode::HeightTurnsGrowth: return "Height, turns, growth";
		}
		return "Pitch, height, angle";
	}

	HelixMode HelixModeFromName(const std::string& p_name, HelixMode p_fallback)
	{
		for (HelixMode mode : HelixModes()) {
			if (p_name == HelixModeName(mode)) {
				return mode;
			}
		}
		return p_fallback;
	}

	const std::vector<HelixAxisMode>& HelixAxisModes()
	{
		static const std::vector<HelixAxisMode> modes = {
			HelixAxisMode::Normal,
			HelixAxisMode::Vertical,
			HelixAxisMode::Horizontal,
			HelixAxisMode::Reference };
		return modes;
	}

	const char* HelixAxisModeName(HelixAxisMode p_mode)
	{
		switch (p_mode) {
		case HelixAxisMode::Normal: return "Normal";
		case HelixAxisMode::Vertical: return "Vertical";
		case HelixAxisMode::Horizontal: return "Horizontal";
		case HelixAxisMode::Reference: return "Reference";
		}
		return "Vertical";
	}

	const char* HelixAxisModeLabel(HelixAxisMode p_mode)
	{
		// FreeCAD's wording for the same three axes, and what its panel says about the picked
		// one.
		switch (p_mode) {
		case HelixAxisMode::Normal: return "Normal sketch axis";
		case HelixAxisMode::Vertical: return "Vertical sketch axis";
		case HelixAxisMode::Horizontal: return "Horizontal sketch axis";
		case HelixAxisMode::Reference: return "Pick a reference (datum line or edge)";
		}
		return "Vertical sketch axis";
	}

	HelixAxisMode HelixAxisModeFromName(
		const std::string& p_name,
		HelixAxisMode p_fallback)
	{
		for (HelixAxisMode mode : HelixAxisModes()) {
			if (p_name == HelixAxisModeName(mode)) {
				return mode;
			}
		}
		return p_fallback;
	}
}
