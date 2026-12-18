#pragma once
#include "feature/Feature.h"
namespace MOON { 

	class SketcherFeature :public ProfileFeature {
	public:
		SketcherFeature(const std::string& p_name);
		virtual ~SketcherFeature() override;
		/** A sketch hands on a wire: there is nothing to merge, and the names of its
		 * elements are what the features above reference, so it is left alone. */
		virtual bool isRefineActive() const override { return false; }
		/** The profile face the sketch's business side computed for the feature: consumers
		 * such as a pad or a pipe use this shape, never the sketch editing object. It is
		 * stored with the feature model and set by the SetSketchResult command. */
		const Part::TopoShape& GetProfileShape() const { return m_profileShape; }
		void SetProfileShape(Part::TopoShape p_shape) { m_profileShape = std::move(p_shape); }
	private:
		Part::TopoShape m_profileShape;
	};
}
