#include "feature/PipeMode.h"

namespace MOON
{
	const std::vector<PipeMode>& PipeModes()
	{
		static const std::vector<PipeMode> modes = {
			PipeMode::Standard, PipeMode::Fixed, PipeMode::Frenet, PipeMode::Binormal };
		return modes;
	}

	const char* PipeModeName(PipeMode p_mode)
	{
		switch (p_mode) {
		case PipeMode::Standard: return "Standard";
		case PipeMode::Fixed: return "Fixed";
		case PipeMode::Frenet: return "Frenet";
		case PipeMode::Binormal: return "Binormal";
		}
		return "Standard";
	}

	const char* PipeModeLabel(PipeMode p_mode)
	{
		// The labels FreeCAD's pipe task shows for the same choices.
		switch (p_mode) {
		case PipeMode::Standard: return "Standard (corrected Frenet)";
		case PipeMode::Fixed: return "Fixed";
		case PipeMode::Frenet: return "Frenet";
		case PipeMode::Binormal: return "Binormal";
		}
		return "Standard (corrected Frenet)";
	}

	PipeMode PipeModeFromName(const std::string& p_name, PipeMode p_fallback)
	{
		for (PipeMode mode : PipeModes()) {
			if (p_name == PipeModeName(mode)) {
				return mode;
			}
		}
		return p_fallback;
	}

	const std::vector<PipeTransition>& PipeTransitions()
	{
		static const std::vector<PipeTransition> transitions = {
			PipeTransition::Transformed,
			PipeTransition::RightCorner,
			PipeTransition::RoundCorner };
		return transitions;
	}

	const char* PipeTransitionName(PipeTransition p_transition)
	{
		switch (p_transition) {
		case PipeTransition::Transformed: return "Transformed";
		case PipeTransition::RightCorner: return "RightCorner";
		case PipeTransition::RoundCorner: return "RoundCorner";
		}
		return "Transformed";
	}

	const char* PipeTransitionLabel(PipeTransition p_transition)
	{
		switch (p_transition) {
		case PipeTransition::Transformed: return "Transformed";
		case PipeTransition::RightCorner: return "Right corner";
		case PipeTransition::RoundCorner: return "Round corner";
		}
		return "Transformed";
	}

	PipeTransition PipeTransitionFromName(
		const std::string& p_name,
		PipeTransition p_fallback)
	{
		for (PipeTransition transition : PipeTransitions()) {
			if (p_name == PipeTransitionName(transition)) {
				return transition;
			}
		}
		return p_fallback;
	}
}
