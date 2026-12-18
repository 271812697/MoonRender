#include "Interactive/Widgets/PrimitiveCylinder.h"
#include "Interactive/Im3DRenderer.h"

#include "Interactive/MathUtil/MathUtil.h"

#include "core/component/CTopoShape.h"
#include "core/geometry/GeometryService.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "TopoShape.h"


namespace MOON {
	
	PrimitiveCylinder::PrimitiveCylinder(const std::string& name) :PrimitiveShape(name), m_edit(*renderer)
	{
		translation = { 0,0,0 };
		normal = { 0,0,1 };
		height = 1.0f;
		radiusTop = 0.5f;
		radiusBottom = 0.5f;
	}
	PrimitiveCylinder::~PrimitiveCylinder()
	{
	}
	void PrimitiveCylinder::onUpdate()
	{
		m_edit.edit(renderer->makeId("cylinder"), translation, normal, height, radiusTop, radiusBottom);
		

	}

	void PrimitiveCylinder::createTopoShape()
	{	
		auto& geo = GeometryService::Get();
		const Geometry::GeometryResultHandle cylinder = geo.MakeCylinder(radiusTop, height);
		FeatureRef topoActor = FeatureOps::Create("Feature3D", "CylinderFearture", "Cylinder", 0);
		if (!topoActor) {
			geo.ReleaseResult(cylinder);
			return;
		}

		Eigen::Matrix4f mat1 = Coord3( Eigen::Vector3f(0,0,-1)*height * 0.5, Eigen::Matrix3f::Identity(), { 1,1,1 });
		
		Eigen::Matrix4f mat2 = Coord3({ 0,0,0 }, RotationMatrixZ(normal), {1,1,1});
		Eigen::Matrix4f mat3 = Coord3(translation, Eigen::Matrix3f::Identity(), { 1,1,1 });
		Eigen::Matrix4f mat = mat3*mat2* mat1;
		Base::Matrix4D mm(
			mat(0,0), mat(0, 1),mat(0, 2), mat(0, 3),
			mat(1, 0), mat(1, 1), mat(1, 2), mat(1, 3),
			mat(2, 0), mat(2, 1), mat(2, 2), mat(2, 3),
			mat(3, 0), mat(3, 1), mat(3, 2), mat(3, 3)
		);
		const Geometry::GeometryResultHandle transformed = geo.TransformShape(cylinder, mm);
		geo.ReleaseResult(cylinder);
		FeatureOps::SetFeatureShape(topoActor, geo.TakeShape(transformed));
		FeatureOps::MakeDoneAsync(topoActor);
	}
}
