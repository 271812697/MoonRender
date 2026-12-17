#include "Interactive/Widgets/PrimitiveSphere.h"
#include "Interactive/Im3DRenderer.h"

#include "Interactive/MathUtil/MathUtil.h"
#include "core/component/CTopoShape.h"
#include "core/geometry/GeometryService.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "TopoShape.h"

namespace MOON {
	
	PrimitiveSphere::PrimitiveSphere(const std::string& name) :PrimitiveShape(name), m_edit(*renderer)
	{
		translation = { 0,0,0 };
		radius = 1.0f;
	}
	PrimitiveSphere::~PrimitiveSphere()
	{
	}
	void PrimitiveSphere::onUpdate()
	{
		m_edit.edit(renderer->makeId("Sphere"), translation, radius);
	}

	void PrimitiveSphere::createTopoShape()
	{	
		const Geometry::GeometryResult sphere
			= GeometryService::Get().MakeSphere(radius);
		Feature* topoActor = FeatureOps::Create("Feature3D", "SphereFeature", "Sphere", 0);
		Part::TopoShape& topo = FeatureOps::FeatureShape(*topoActor);

		Eigen::Matrix4f mat3 = Coord3(translation, Eigen::Matrix3f::Identity(), { 1,1,1 });
		Eigen::Matrix4f mat =  mat3;
		Base::Matrix4D mm(
			mat(0,0), mat(0, 1),mat(0, 2), mat(0, 3),
			mat(1, 0), mat(1, 1), mat(1, 2), mat(1, 3),
			mat(2, 0), mat(2, 1), mat(2, 2), mat(2, 3),
			mat(3, 0), mat(3, 1), mat(3, 2), mat(3, 3)
		);
		
		const Geometry::GeometryResult transformed
			= GeometryService::Get().TransformShape(sphere.shape.getShape(), mm);
		topo.setShape(transformed.shape.getShape(), false);
		topoActor->makeDone();
	}

}
