#include "feature/MoonDocument.h"
#include "feature/FeatureType.h"

#include <tinyxml2.h>
#include <Core/SceneSystem/Scene.h>
#include <Ecs/EntityInfoOps.h>

#include <cstdio>
#include <memory>
#include <sstream>
#include <vector>
#include <filesystem>

#include "Geometry.h"
#include "Sketcher/SketcherObj.h"
#include "Sketcher/SketcherObjManager.h"
#include "core/component/CTopoShape.h"
#include "core/log.h"
#include "feature/DatumPlaneMode.h"
#include "feature/PipeMode.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include "feature/HelixMode.h"

namespace MOON
{
	namespace
	{
		constexpr int kVersion = 1;
		constexpr const char* kRoot = "MoonDocument";
		constexpr const char* kBody = "Body";
		constexpr const char* kFeature = "Feature";
		constexpr const char* kPose = "Pose";
		constexpr const char* kReferences = "References";
		constexpr const char* kSub = "Sub";
		constexpr const char* kName = "Name";
		constexpr const char* kSketch = "Sketch";
		constexpr const char* kGeometry = "Geometry";
		constexpr const char* kConstraint = "Constraint";
		constexpr const char* kParameters = "Parameters";
		constexpr const char* kUpToFace = "UpToFace";
		constexpr const char* kHidden = "Hidden";
		constexpr const char* kActor = "Actor";

		/** Opens a document for reading or writing.
		 *
		 * The path arrives as UTF-8, which is what Qt hands over, and the wide API is
		 * what understands it on Windows: fopen() would read the bytes as the local code
		 * page and fail on any path with a character outside it. */
		FILE* openStream(const std::string& p_path, bool p_write)
		{
#ifdef _WIN32
			return _wfopen(
				std::filesystem::u8path(p_path).c_str(),
				p_write ? L"wb" : L"rb");
#else
			return std::fopen(p_path.c_str(), p_write ? "wb" : "rb");
#endif
		}

		// ------------------------------------------------------------- small values
		/** A number written so that reading it back gives the same double: a fixed
		 * number of decimals would round a sketch coordinate away. */
		std::string num(double p_value)
		{
			char buffer[48] = { 0 };
			std::snprintf(buffer, sizeof(buffer), "%.17g", p_value);
			return std::string(buffer);
		}

		std::string join(const std::vector<double>& p_values)
		{
			std::string text;
			for (const double value : p_values) {
				if (!text.empty()) {
					text += ' ';
				}
				text += num(value);
			}
			return text;
		}

		std::vector<double> split(const char* p_text)
		{
			std::vector<double> values;
			if (p_text == nullptr) {
				return values;
			}
			std::istringstream stream(p_text);
			double value = 0.0;
			while (stream >> value) {
				values.push_back(value);
			}
			return values;
		}

		void setNumber(tinyxml2::XMLElement& p_node, const char* p_name, double p_value)
		{
			p_node.SetAttribute(p_name, num(p_value).c_str());
		}

		void setText(tinyxml2::XMLElement& p_node, const char* p_name, const std::string& p_text)
		{
			p_node.SetAttribute(p_name, p_text.c_str());
		}

		void setValues(
			tinyxml2::XMLElement& p_node,
			const char* p_name,
			const std::vector<double>& p_values
		)
		{
			setText(p_node, p_name, join(p_values));
		}

		double getNumber(
			const tinyxml2::XMLElement& p_node,
			const char* p_name,
			double p_default = 0.0
		)
		{
			return p_node.DoubleAttribute(p_name, p_default);
		}

		int getInt(const tinyxml2::XMLElement& p_node, const char* p_name, int p_default = 0)
		{
			return p_node.IntAttribute(p_name, p_default);
		}

		bool getFlag(const tinyxml2::XMLElement& p_node, const char* p_name, bool p_default = false)
		{
			return p_node.IntAttribute(p_name, p_default ? 1 : 0) != 0;
		}

		std::string getText(
			const tinyxml2::XMLElement& p_node,
			const char* p_name,
			const char* p_default = ""
		)
		{
			const char* value = p_node.Attribute(p_name);
			return value != nullptr ? std::string(value) : std::string(p_default);
		}

		std::vector<double> getValues(const tinyxml2::XMLElement& p_node, const char* p_name)
		{
			return split(p_node.Attribute(p_name));
		}

		Base::Vector3d toPoint(const std::vector<double>& p_values, size_t p_offset = 0)
		{
			if (p_values.size() < p_offset + 3) {
				return Base::Vector3d();
			}
			return Base::Vector3d(
				p_values[p_offset],
				p_values[p_offset + 1],
				p_values[p_offset + 2]);
		}

		Base::Vector3d getPoint(const tinyxml2::XMLElement& p_node, const char* p_name)
		{
			return toPoint(getValues(p_node, p_name));
		}

		std::string components(const Base::Vector3d& p_point)
		{
			return join({ p_point.x, p_point.y, p_point.z });
		}

		std::vector<double> fromPoint(const Base::Vector3d& p_point)
		{
			return { p_point.x, p_point.y, p_point.z };
		}

		int indexOf(const std::vector<Feature*>& p_features, const Feature* p_feature)
		{
			if (p_feature == nullptr) {
				return -1;
			}
			for (int i = 0; i < static_cast<int>(p_features.size()); ++i) {
				if (p_features[i] == p_feature) {
					return i;
				}
			}
			return -1;
		}

		Feature* at(const std::vector<Feature*>& p_features, int p_index)
		{
			if (p_index < 0 || p_index >= static_cast<int>(p_features.size())) {
				return nullptr;
			}
			return p_features[p_index];
		}

		std::vector<int> indicesOf(
			const std::vector<Feature*>& p_features,
			const std::vector<Feature*>& p_targets
		)
		{
			std::vector<int> indices;
			for (const Feature* feature : p_targets) {
				const int index = indexOf(p_features, feature);
				if (index >= 0) {
					indices.push_back(index);
				}
			}
			return indices;
		}

		std::vector<int> getIndices(const tinyxml2::XMLElement& p_node, const char* p_name)
		{
			std::vector<int> indices;
			for (const double value : getValues(p_node, p_name)) {
				indices.push_back(static_cast<int>(value));
			}
			return indices;
		}

		void setIndices(
			tinyxml2::XMLElement& p_node,
			const char* p_name,
			const std::vector<int>& p_indices
		)
		{
			std::vector<double> values;
			values.reserve(p_indices.size());
			for (const int index : p_indices) {
				values.push_back(index);
			}
			setValues(p_node, p_name, values);
		}

		std::vector<double> poleValues(const std::vector<Base::Vector3d>& p_poles)
		{
			std::vector<double> values;
			values.reserve(p_poles.size() * 3);
			for (const Base::Vector3d& pole : p_poles) {
				values.push_back(pole.x);
				values.push_back(pole.y);
				values.push_back(pole.z);
			}
			return values;
		}

		std::vector<Base::Vector3d> toPoles(const std::vector<double>& p_values)
		{
			std::vector<Base::Vector3d> poles;
			for (size_t i = 0; i + 2 < p_values.size(); i += 3) {
				poles.push_back(toPoint(p_values, i));
			}
			return poles;
		}

		// --------------------------------------------------------------- visibility
		/** Every actor hanging under p_actor that was switched off on its own.
		 *
		 * The tree view's eye is SetActive(), and the actors below a feature - the two
		 * render anchors and the topology ones (Solid_*, Shell_*, Face_*, Edge_*) - are
		 * built again by the recompute. Their names come from the topology itself, so
		 * they are the same names on the next load: that is what makes it possible to
		 * switch them off again. */
		void collectHiddenActors(
			Core::SceneSystem::Scene& p_scene,
			::Ecs::Entity p_entity,
			std::vector<std::string>& p_names)
		{
			// By entity and row (stage C of docs/FeatureRebuild.md): the names and the own
			// active flag live in EntityInfoManager, the hierarchy in the TransformManager.
			::Ecs::EntityInfoManager& infos = p_scene.GetEntityInfoManager();
			for (const ::Ecs::Entity child : ::Ecs::ChildrenOf(p_scene, p_entity)) {
				if (!infos.IsActiveSelf(child)) {
					p_names.push_back(infos.GetName(child));
				}
				collectHiddenActors(p_scene, child, p_names);
			}
		}

		/** The child entity called p_name below p_entity, or a null entity. */
		::Ecs::Entity findChildEntity(
			Core::SceneSystem::Scene& p_scene,
			::Ecs::Entity p_entity,
			const std::string& p_name)
		{
			::Ecs::EntityInfoManager& infos = p_scene.GetEntityInfoManager();
			for (const ::Ecs::Entity child : ::Ecs::ChildrenOf(p_scene, p_entity)) {
				if (infos.GetName(child) == p_name) {
					return child;
				}
				const ::Ecs::Entity found = findChildEntity(p_scene, child, p_name);
				if (!found.isNull()) {
					return found;
				}
			}
			return {};
		}

		// ------------------------------------------------------------------- colour
		/** Reads the colour a feature's faces are drawn with.
		 *
		 * It is the shape's own appearance (CTopoShape::GetColor), which is what a
		 * feature is told apart by - not a material: the colour is applied to the
		 * material the feature already has, and a document never carries materials
		 * (they belong to the renderer). White and opaque is what every shape is made
		 * with, so that one is not written at all. */
		bool isDefaultColor(const Maths::FVector4& p_color)
		{
			return std::abs(p_color.x - 1.0f) < 1.0e-4f
				&& std::abs(p_color.y - 1.0f) < 1.0e-4f
				&& std::abs(p_color.z - 1.0f) < 1.0e-4f
				&& std::abs(p_color.w - 1.0f) < 1.0e-4f;
		}

		void writeColor(tinyxml2::XMLElement& p_node, Feature& p_feature)
		{
			// The colour is part of the shape, and the shape's render handle belongs to the
			// entity (feature/FeatureOps.h) - asking for it by entity is what survives the
			// feature itself stopping being an actor (stage S4).
			auto* shape = FeatureOps::FeatureShapeHandle(p_feature);
			if (shape == nullptr) {
				return;
			}
			const Maths::FVector4 color = shape->GetColor();
			if (isDefaultColor(color)) {
				return;
			}
			setValues(p_node, "color", { color.x, color.y, color.z, color.w });
		}

		void readColor(const tinyxml2::XMLElement& p_node, Feature& p_feature)
		{
			const std::vector<double> values = getValues(p_node, "color");
			if (values.size() < 3) {
				return;
			}
			auto* shape = FeatureOps::FeatureShapeHandle(p_feature);
			if (shape == nullptr) {
				return;
			}
			shape->SetColor(Maths::FVector4(
				static_cast<float>(values[0]),
				static_cast<float>(values[1]),
				static_cast<float>(values[2]),
				values.size() >= 4 ? static_cast<float>(values[3]) : 1.0f));
		}

		// ----------------------------------------------------------------- geometry
		const char* geometryTypeName(const Part::Geometry* p_geo)
		{
			if (p_geo == nullptr) {
				return nullptr;
			}
			if (p_geo->is<Part::GeomPoint>()) {
				return "GeomPoint";
			}
			if (p_geo->is<Part::GeomLineSegment>()) {
				return "GeomLineSegment";
			}
			if (p_geo->is<Part::GeomCircle>()) {
				return "GeomCircle";
			}
			if (p_geo->is<Part::GeomArcOfCircle>()) {
				return "GeomArcOfCircle";
			}
			if (p_geo->is<Part::GeomEllipse>()) {
				return "GeomEllipse";
			}
			if (p_geo->is<Part::GeomArcOfEllipse>()) {
				return "GeomArcOfEllipse";
			}
			if (p_geo->is<Part::GeomBSplineCurve>()) {
				return "GeomBSplineCurve";
			}
			if (p_geo->is<Part::GeomBezierCurve>()) {
				return "GeomBezierCurve";
			}
			return nullptr;
		}

		void writeGeometry(
			tinyxml2::XMLElement& p_parent,
			const Part::Geometry* p_geo,
			bool p_visible,
			bool p_external = false
		)
		{
			const char* type = geometryTypeName(p_geo);
			if (type == nullptr) {
				CORE_WARN(
					"[MoonDocument] a {0} curve has no writer yet; it is left out of the file",
					p_geo != nullptr ? p_geo->getTypeId().getName() : "null");
				return;
			}
			tinyxml2::XMLElement* node = p_parent.GetDocument()->NewElement(kGeometry);
			node->SetAttribute("type", type);
			node->SetAttribute("construction", p_geo->getConstruction() ? 1 : 0);
			node->SetAttribute("visible", p_visible ? 1 : 0);
			if (p_external) {
				// A reference the external geometry tool brought in: the sketch keeps it
				// as a plain curve next to its own, and the constraints that name it count
				// their ids from the end of that block - so the order here is what makes
				// them land on the same curves after a load.
				node->SetAttribute("external", 1);
			}
			if (p_geo->is<Part::GeomPoint>()) {
				const auto* point = static_cast<const Part::GeomPoint*>(p_geo);
				setText(*node, "p", components(point->getPoint()));
			}
			else if (p_geo->is<Part::GeomLineSegment>()) {
				const auto* line = static_cast<const Part::GeomLineSegment*>(p_geo);
				setText(*node, "p1", components(line->getStartPoint()));
				setText(*node, "p2", components(line->getEndPoint()));
			}
			else if (p_geo->is<Part::GeomCircle>()) {
				const auto* circle = static_cast<const Part::GeomCircle*>(p_geo);
				setText(*node, "center", components(circle->getCenter()));
				setNumber(*node, "radius", circle->getRadius());
			}
			else if (p_geo->is<Part::GeomArcOfCircle>()) {
				const auto* arc = static_cast<const Part::GeomArcOfCircle*>(p_geo);
				double first = 0.0;
				double last = 0.0;
				arc->getRange(first, last, /*emulateCCWXY=*/true);
				setText(*node, "center", components(arc->getCenter()));
				setNumber(*node, "radius", arc->getRadius());
				setNumber(*node, "first", first);
				setNumber(*node, "last", last);
			}
			else if (p_geo->is<Part::GeomEllipse>()) {
				const auto* ellipse = static_cast<const Part::GeomEllipse*>(p_geo);
				setText(*node, "center", components(ellipse->getCenter()));
				setNumber(*node, "major", ellipse->getMajorRadius());
				setNumber(*node, "minor", ellipse->getMinorRadius());
				setText(*node, "majorDir", components(ellipse->getMajorAxisDir()));
			}
			else if (p_geo->is<Part::GeomArcOfEllipse>()) {
				const auto* arc = static_cast<const Part::GeomArcOfEllipse*>(p_geo);
				double first = 0.0;
				double last = 0.0;
				arc->getRange(first, last, /*emulateCCWXY=*/true);
				setText(*node, "center", components(arc->getCenter()));
				setNumber(*node, "major", arc->getMajorRadius());
				setNumber(*node, "minor", arc->getMinorRadius());
				setText(*node, "majorDir", components(arc->getMajorAxisDir()));
				setNumber(*node, "first", first);
				setNumber(*node, "last", last);
			}
			else if (p_geo->is<Part::GeomBSplineCurve>()) {
				const auto* spline = static_cast<const Part::GeomBSplineCurve*>(p_geo);
				std::vector<double> multiplicities;
				for (const int value : spline->getMultiplicities()) {
					multiplicities.push_back(value);
				}
				setValues(*node, "poles", poleValues(spline->getPoles()));
				setValues(*node, "weights", spline->getWeights());
				setValues(*node, "knots", spline->getKnots());
				setValues(*node, "multiplicities", multiplicities);
				node->SetAttribute("degree", spline->getDegree());
				node->SetAttribute("periodic", spline->isPeriodic() ? 1 : 0);
			}
			else if (p_geo->is<Part::GeomBezierCurve>()) {
				const auto* bezier = static_cast<const Part::GeomBezierCurve*>(p_geo);
				setValues(*node, "poles", poleValues(bezier->getPoles()));
				setValues(*node, "weights", bezier->getWeights());
			}
			p_parent.InsertEndChild(node);
		}

		std::unique_ptr<Part::Geometry> readGeometry(const tinyxml2::XMLElement& p_node)
		{
			const std::string type = getText(p_node, "type");
			if (type == "GeomPoint") {
				auto geo = std::make_unique<Part::GeomPoint>();
				geo->setPoint(getPoint(p_node, "p"));
				return geo;
			}
			if (type == "GeomLineSegment") {
				auto geo = std::make_unique<Part::GeomLineSegment>();
				geo->setPoints(getPoint(p_node, "p1"), getPoint(p_node, "p2"));
				return geo;
			}
			if (type == "GeomCircle") {
				auto geo = std::make_unique<Part::GeomCircle>();
				geo->setCenter(getPoint(p_node, "center"));
				geo->setRadius(getNumber(p_node, "radius"));
				return geo;
			}
			if (type == "GeomArcOfCircle") {
				auto geo = std::make_unique<Part::GeomArcOfCircle>();
				geo->setCenter(getPoint(p_node, "center"));
				geo->setRadius(getNumber(p_node, "radius"));
				geo->setRange(
					getNumber(p_node, "first"),
					getNumber(p_node, "last"),
					/*emulateCCWXY=*/true);
				return geo;
			}
			if (type == "GeomEllipse") {
				auto geo = std::make_unique<Part::GeomEllipse>();
				geo->setCenter(getPoint(p_node, "center"));
				geo->setMajorRadius(getNumber(p_node, "major"));
				geo->setMinorRadius(getNumber(p_node, "minor"));
				geo->setMajorAxisDir(getPoint(p_node, "majorDir"));
				return geo;
			}
			if (type == "GeomArcOfEllipse") {
				auto geo = std::make_unique<Part::GeomArcOfEllipse>();
				geo->setCenter(getPoint(p_node, "center"));
				geo->setMajorRadius(getNumber(p_node, "major"));
				geo->setMinorRadius(getNumber(p_node, "minor"));
				geo->setMajorAxisDir(getPoint(p_node, "majorDir"));
				geo->setRange(
					getNumber(p_node, "first"),
					getNumber(p_node, "last"),
					/*emulateCCWXY=*/true);
				return geo;
			}
			if (type == "GeomBSplineCurve") {
				std::vector<int> multiplicities;
				for (const double value : getValues(p_node, "multiplicities")) {
					multiplicities.push_back(static_cast<int>(value));
				}
				return std::make_unique<Part::GeomBSplineCurve>(
					toPoles(getValues(p_node, "poles")),
					getValues(p_node, "weights"),
					getValues(p_node, "knots"),
					multiplicities,
					getInt(p_node, "degree", 3),
					getFlag(p_node, "periodic"),
					/*checkrational=*/true);
			}
			if (type == "GeomBezierCurve") {
				return std::make_unique<Part::GeomBezierCurve>(
					toPoles(getValues(p_node, "poles")),
					getValues(p_node, "weights"));
			}
			return nullptr;
		}

		// -------------------------------------------------------------- constraints
		void writeConstraint(
			tinyxml2::XMLElement& p_parent,
			const Sketcher::Constraint* p_constraint
		)
		{
			tinyxml2::XMLElement* node = p_parent.GetDocument()->NewElement(kConstraint);
			node->SetAttribute("type", static_cast<int>(p_constraint->Type));
			node->SetAttribute("first", p_constraint->First);
			node->SetAttribute("firstPos", static_cast<int>(p_constraint->FirstPos));
			node->SetAttribute("second", p_constraint->Second);
			node->SetAttribute("secondPos", static_cast<int>(p_constraint->SecondPos));
			node->SetAttribute("third", p_constraint->Third);
			node->SetAttribute("thirdPos", static_cast<int>(p_constraint->ThirdPos));
			setNumber(*node, "value", p_constraint->getValue());
			node->SetAttribute("driving", p_constraint->isDriving ? 1 : 0);
			node->SetAttribute("visible", p_constraint->isVisible ? 1 : 0);
			node->SetAttribute("active", p_constraint->isActive ? 1 : 0);
			if (p_constraint->Type == Sketcher::ConstraintType::InternalAlignment) {
				// Which internal element of a curve this is: the axes and focuses an
				// ellipse was exposed with. Without it the constraint would come back
				// as an alignment of no particular kind and the ellipse would lose the
				// link to its own internals.
				node->SetAttribute("alignmentType", static_cast<int>(p_constraint->AlignmentType));
				node->SetAttribute("alignmentIndex", p_constraint->InternalAlignmentIndex);
			}
			p_parent.InsertEndChild(node);
		}

		std::unique_ptr<Sketcher::Constraint> readConstraint(const tinyxml2::XMLElement& p_node)
		{
			auto constraint = std::make_unique<Sketcher::Constraint>();
			constraint->Type = static_cast<Sketcher::ConstraintType>(
				getInt(p_node, "type", static_cast<int>(Sketcher::ConstraintType::None)));
			constraint->First = getInt(p_node, "first", Sketcher::GeoEnum::GeoUndef);
			constraint->FirstPos = static_cast<Sketcher::PointPos>(
				getInt(p_node, "firstPos", static_cast<int>(Sketcher::PointPos::none)));
			constraint->Second = getInt(p_node, "second", Sketcher::GeoEnum::GeoUndef);
			constraint->SecondPos = static_cast<Sketcher::PointPos>(
				getInt(p_node, "secondPos", static_cast<int>(Sketcher::PointPos::none)));
			constraint->Third = getInt(p_node, "third", Sketcher::GeoEnum::GeoUndef);
			constraint->ThirdPos = static_cast<Sketcher::PointPos>(
				getInt(p_node, "thirdPos", static_cast<int>(Sketcher::PointPos::none)));
			constraint->setValue(getNumber(p_node, "value"));
			constraint->isDriving = getFlag(p_node, "driving", true);
			constraint->isVisible = getFlag(p_node, "visible", true);
			constraint->isActive = getFlag(p_node, "active", true);
			if (constraint->Type == Sketcher::ConstraintType::InternalAlignment) {
				constraint->AlignmentType = static_cast<Sketcher::InternalAlignmentType>(
					getInt(p_node, "alignmentType", 0));
				constraint->InternalAlignmentIndex = getInt(p_node, "alignmentIndex", -1);
			}
			return constraint;
		}

		// ------------------------------------------------------------------- sketch
		void writeSketch(tinyxml2::XMLElement& p_parent, SketcherObj* p_sketch)
		{
			if (p_sketch == nullptr) {
				return;
			}
			tinyxml2::XMLElement* node = p_parent.GetDocument()->NewElement(kSketch);
			const SketcherPlane2D plane = p_sketch->getPlane();
			setText(*node, "origin", components(plane.origin));
			setText(*node, "xAxis", components(plane.xAxis));
			setText(*node, "yAxis", components(plane.yAxis));
			setText(*node, "normal", components(plane.normal));
			node->SetAttribute("drawGrid", p_sketch->isDrawGrid() ? 1 : 0);
			node->SetAttribute("snapGrid", p_sketch->isSnapToGrid() ? 1 : 0);
			setNumber(*node, "gridTargetPx", p_sketch->gridTargetPx());
			for (int i = 0; i <= p_sketch->getHighestCurveIndex(); ++i) {
				const Part::Geometry* geo = p_sketch->getGeometry(i);
				if (geo != nullptr) {
					writeGeometry(*node, geo, p_sketch->isGeometryVisible(i));
				}
			}
			for (int i = 0; i < p_sketch->getExternalGeometryCount(); ++i) {
				const Part::Geometry* geo = p_sketch->getExternalGeometry(i);
				if (geo != nullptr) {
					// The curves of another feature that were projected into this sketch.
					// They are written after the sketch's own, in the order the block
					// holds them, so the ids the constraints use come out the same.
					writeGeometry(*node, geo, true, /*p_external=*/true);
				}
			}
			for (int i = 0; i < p_sketch->getConstraintCount(); ++i) {
				const Sketcher::Constraint* constraint = p_sketch->getConstraint(i);
				if (constraint != nullptr) {
					writeConstraint(*node, constraint);
				}
			}
			p_parent.InsertEndChild(node);
		}

		bool readSketch(const tinyxml2::XMLElement& p_node, SketcherObj* p_sketch)
		{
			if (p_sketch == nullptr) {
				return true;
			}
			// The geometry goes in first: setting the plane also fits the camera, and it
			// has to have something to fit to.
			for (const tinyxml2::XMLElement* child = p_node.FirstChildElement(kGeometry);
				child != nullptr;
				child = child->NextSiblingElement(kGeometry)) {
				std::unique_ptr<Part::Geometry> geo = readGeometry(*child);
				if (geo == nullptr) {
					CORE_ERROR(
						"[MoonDocument] a '{0}' curve cannot be read",
						getText(*child, "type"));
					return false;
				}
				geo->setConstruction(getFlag(*child, "construction"));
				if (getFlag(*child, "external")) {
					// Back into the reference block: addExternalGeometry() numbers it from
					// the end of the block and tells the solver it is fixed, which is what
					// the constraints on it expect.
					if (p_sketch->addExternalGeometry(std::move(geo)) == SketcherObj::NoGeoId) {
						CORE_ERROR(
							"[MoonDocument] the sketch refused the external {0} curve",
							getText(*child, "type"));
						return false;
					}
				}
				else {
					const int geoId = p_sketch->addGeometry(geo);
					if (geoId < 0) {
						CORE_ERROR(
							"[MoonDocument] the sketch refused a {0} curve",
							getText(*child, "type"));
						return false;
					}
					// The flag is kept in two places: on the curve (which is what the
					// shape builder reads) and in the sketch's set of construction
					// curves (what the drawing, the construction toggle and the cleanup
					// of orphaned aids read). addGeometry() moved the curve in, so the
					// set is filled from the value read above.
					p_sketch->setConstruction(geoId, getFlag(*child, "construction"));
					p_sketch->setGeometryVisible(geoId, getFlag(*child, "visible", true));
				}
			}
			for (const tinyxml2::XMLElement* child = p_node.FirstChildElement(kConstraint);
				child != nullptr;
				child = child->NextSiblingElement(kConstraint)) {
				std::unique_ptr<Sketcher::Constraint> constraint = readConstraint(*child);
				if (constraint == nullptr || p_sketch->addConstraint(std::move(constraint)) < 0) {
					CORE_ERROR("[MoonDocument] the sketch refused a constraint");
					return false;
				}
			}
			SketcherPlane2D plane;
			plane.origin = getPoint(p_node, "origin");
			plane.xAxis = getPoint(p_node, "xAxis");
			plane.yAxis = getPoint(p_node, "yAxis");
			plane.normal = getPoint(p_node, "normal");
			p_sketch->setPlane(plane);
			p_sketch->setDrawGrid(getFlag(p_node, "drawGrid", true));
			p_sketch->setSnapToGrid(getFlag(p_node, "snapGrid", false));
			p_sketch->setGridTargetPx(static_cast<float>(getNumber(p_node, "gridTargetPx", 20.0)));
			p_sketch->solve();
			p_sketch->makeDone();
			// A sketch read from a file is not being edited: it has no editing widget,
			// and without one nothing draws it - the curves come from the feature's
			// actor, which the tree view's eye switches off. The widget is built when
			// the sketch is actually opened for editing.
			return true;
		}

		// --------------------------------------------------------------- the feature
		/** Builds the feature a <Feature> element names.
		 *
		 * The list of types lives in FeatureOps (feature/FeatureOps.h) now: a document reads
		 * them, and that table is the only place that has to know them. */
		Feature* createFeature(
			const std::string& p_type,
			const std::string& p_name,
			const std::string& p_tag,
			int p_addSubType
		)
		{
			return FeatureOps::Create(p_type, p_name, p_tag, p_addSubType);
		}

		/** Writes a placement - the position, rotation and scale a node carries, which
		 * is what the property panel's position/rotation/scale fields edit.
		 *
		 * It is written for a feature (its <Pose> element) and for the node of a body.
		 * The features of a body hang under that node, so what they carry is relative
		 * to it: a body whose node was moved would come back at the origin - and take
		 * everything below it along - without the node's own placement in the file. */
		void writePose(
			tinyxml2::XMLElement& p_parent,
			const Maths::FVector3& p_position,
			const Maths::FQuaternion& p_rotation,
			const Maths::FVector3& p_scale
		)
		{
			tinyxml2::XMLElement* node = p_parent.GetDocument()->NewElement(kPose);
			setValues(*node, "pos", { p_position.x, p_position.y, p_position.z });
			setValues(*node, "rot", { p_rotation.x, p_rotation.y, p_rotation.z, p_rotation.w });
			setValues(*node, "scale", { p_scale.x, p_scale.y, p_scale.z });
			p_parent.InsertEndChild(node);
		}

		/** The same, for a body's node: its pose is the transform row of the body's entity
		 * (stage C of docs/FeatureRebuild.md - the editor object that carried it is gone). */
		void writePose(
			tinyxml2::XMLElement& p_parent,
			Core::SceneSystem::Scene& p_scene,
			::Ecs::Entity p_entity
		)
		{
			Ecs::TransformManager const& transforms = p_scene.GetTransformManager();
			Ecs::TransformManager::Instance const instance = transforms.GetInstance(p_entity);
			if (instance == 0) {
				return;
			}
			writePose(
				p_parent,
				transforms.GetLocalPosition(instance),
				transforms.GetLocalRotation(instance),
				transforms.GetLocalScale(instance));
		}

		/** The same, for a feature: its pose is the transform row of its entity, which is what
		 * a feature carries instead of an actor's transform member (stage S4). */
		void writePose(tinyxml2::XMLElement& p_parent, const Feature& p_feature)
		{
			Maths::FVector3 position(0.0f, 0.0f, 0.0f);
			Maths::FQuaternion rotation;
			Maths::FVector3 scale(1.0f, 1.0f, 1.0f);
			FeatureOps::FeatureLocalPose(p_feature, position, rotation, scale);
			writePose(p_parent, position, rotation, scale);
		}

		/** The same, for a body's node: the file's <Pose> is laid over the pose the entity's
		 * transform row already has, one part at a time. */
		void readPose(
			const tinyxml2::XMLElement& p_node,
			Core::SceneSystem::Scene& p_scene,
			::Ecs::Entity p_entity
		)
		{
			const tinyxml2::XMLElement* pose = p_node.FirstChildElement(kPose);
			if (pose == nullptr) {
				return;
			}
			Ecs::TransformManager& transforms = p_scene.GetTransformManager();
			Ecs::TransformManager::Instance const instance = transforms.GetInstance(p_entity);
			if (instance == 0) {
				return;
			}
			const std::vector<double> position = getValues(*pose, "pos");
			const std::vector<double> rotation = getValues(*pose, "rot");
			const std::vector<double> scale = getValues(*pose, "scale");
			if (position.size() >= 3) {
				transforms.SetLocalPosition(
					instance, Maths::FVector3(position[0], position[1], position[2]));
			}
			if (rotation.size() >= 4) {
				transforms.SetLocalRotation(instance,
					Maths::FQuaternion(rotation[0], rotation[1], rotation[2], rotation[3]));
			}
			if (scale.size() >= 3) {
				transforms.SetLocalScale(
					instance, Maths::FVector3(scale[0], scale[1], scale[2]));
			}
		}

		/** The same, for a feature: what the file carries is laid over the pose the entity's row
		 * already has, so a <Pose> that only names one of the three keeps the other two (which is
		 * what the transform overload above does one part at a time). */
		void readPose(const tinyxml2::XMLElement& p_node, Feature& p_feature)
		{
			const tinyxml2::XMLElement* pose = p_node.FirstChildElement(kPose);
			if (pose == nullptr) {
				return;
			}
			Maths::FVector3 position(0.0f, 0.0f, 0.0f);
			Maths::FQuaternion rotation;
			Maths::FVector3 scale(1.0f, 1.0f, 1.0f);
			FeatureOps::FeatureLocalPose(p_feature, position, rotation, scale);

			const std::vector<double> positionValues = getValues(*pose, "pos");
			if (positionValues.size() >= 3) {
				position = Maths::FVector3(positionValues[0], positionValues[1], positionValues[2]);
			}
			const std::vector<double> rotationValues = getValues(*pose, "rot");
			if (rotationValues.size() >= 4) {
				rotation = Maths::FQuaternion(
					rotationValues[0], rotationValues[1], rotationValues[2], rotationValues[3]);
			}
			const std::vector<double> scaleValues = getValues(*pose, "scale");
			if (scaleValues.size() >= 3) {
				scale = Maths::FVector3(scaleValues[0], scaleValues[1], scaleValues[2]);
			}
			FeatureOps::SetFeatureLocalPose(p_feature, position, rotation, scale);
		}

		void writeReferences(tinyxml2::XMLElement& p_parent, const Feature& p_feature)
		{
			tinyxml2::XMLDocument* doc = p_parent.GetDocument();
			tinyxml2::XMLElement* node = doc->NewElement(kReferences);
			const std::vector<std::string>& values = p_feature.getSubValues();
			const std::vector<std::vector<std::string>>& names = p_feature.getReferenceNames();
			for (int i = 0; i < static_cast<int>(values.size()); ++i) {
				tinyxml2::XMLElement* sub = doc->NewElement(kSub);
				setText(*sub, "value", values[i]);
				if (i < static_cast<int>(names.size())) {
					for (const std::string& name : names[i]) {
						tinyxml2::XMLElement* nameNode = doc->NewElement(kName);
						nameNode->SetText(name.c_str());
						sub->InsertEndChild(nameNode);
					}
				}
				node->InsertEndChild(sub);
			}
			p_parent.InsertEndChild(node);
		}

		void readReferences(const tinyxml2::XMLElement& p_node, Feature& p_feature)
		{
			const tinyxml2::XMLElement* references = p_node.FirstChildElement(kReferences);
			if (references == nullptr) {
				return;
			}
			std::vector<std::string> values;
			std::vector<std::vector<std::string>> names;
			for (const tinyxml2::XMLElement* sub = references->FirstChildElement(kSub);
				sub != nullptr;
				sub = sub->NextSiblingElement(kSub)) {
				values.push_back(getText(*sub, "value"));
				std::vector<std::string> subNames;
				for (const tinyxml2::XMLElement* name = sub->FirstChildElement(kName);
					name != nullptr;
					name = name->NextSiblingElement(kName)) {
					const char* value = name->GetText();
					if (value != nullptr) {
						subNames.push_back(value);
					}
				}
				names.push_back(std::move(subNames));
			}
			p_feature.setSubValues(values);
			p_feature.setReferenceNames(names);
		}

		/** The face an "up to face" pad or pocket ends at: the feature it was
		 * picked on, the name of the element, and the mapped names it was last
		 * seen under. The feature is an index into the body's chain, which is
		 * only turned into a pointer once every feature of the file exists. */
		struct StoredUpToFace
		{
			int feature = -1;
			std::string value;
			std::vector<std::string> names;
		};

		StoredUpToFace readUpToFace(const tinyxml2::XMLElement& p_node)
		{
			StoredUpToFace result;
			const tinyxml2::XMLElement* parameters = p_node.FirstChildElement(kParameters);
			const tinyxml2::XMLElement* node = parameters != nullptr
				? parameters->FirstChildElement(kUpToFace) : nullptr;
			if (node == nullptr) {
				return result;
			}
			result.feature = getInt(*node, "feature", -1);
			result.value = getText(*node, "value");
			for (const tinyxml2::XMLElement* name = node->FirstChildElement(kName);
				name != nullptr;
				name = name->NextSiblingElement(kName)) {
				const char* value = name->GetText();
				if (value != nullptr) {
					result.names.push_back(value);
				}
			}
			return result;
		}

		void writeParameters(tinyxml2::XMLElement& p_parent, Feature& p_feature)
		{
			tinyxml2::XMLElement* node = p_parent.GetDocument()->NewElement(kParameters);
			// The chain the indices below point into is the one of the body this feature
			// belongs to. It used to be asked of FeatureBody::Active(), which *makes* a body
			// when there is none - saving a document would create one as a side effect (and
			// that body's scene node a frame later, on a scene that may be going away).
			static const std::vector<Feature*> kNoChain;
			FeatureBody* owningBody = p_feature.getBody();
			const std::vector<Feature*> all = owningBody != nullptr
				? owningBody->getFeatures()
				: kNoChain;
			if (FeatureOps::IsType(p_feature, "SketcherFeature")) {
				writeSketch(*node, FeatureOps::SketcherObjectOf(p_feature));
			}
			else if (FeatureOps::IsType(p_feature, "ExtrudeFeature")) {
				// The seven values are read from the row under the same keys it keeps them in;
				// the direction is the geometry row and the up-to-face reference is written as
				// the reference it is, below.
				setNumber(*node, "lengthForward", FeatureOps::ExtrudeLengthForward(p_feature));
				setNumber(*node, "angleForward", FeatureOps::ExtrudeAngleForward(p_feature));
				setNumber(*node, "lengthRev", FeatureOps::ExtrudeLengthRev(p_feature));
				setNumber(*node, "angleRev", FeatureOps::ExtrudeAngleRev(p_feature));
				const gp_Vec finalDir = FeatureOps::ExtrudeDirection(p_feature);
				setValues(*node, "finalDir", { finalDir.X(), finalDir.Y(), finalDir.Z() });
				node->SetAttribute("dirType", FeatureOps::ExtrudeDirType(p_feature));
				node->SetAttribute("extrudeType", FeatureOps::ExtrudeTypeOf(p_feature));
				node->SetAttribute("addSubType", FeatureOps::ExtrudeAddSubType(p_feature));
				if (FeatureOps::ExtrudeTypeOf(p_feature) == 2) {
					// The face is written as the reference it is - the feature it
					// was picked on and the name of the element - so it lands on
					// whatever that shape looks like when the file is read again.
					// Writing the shape itself would freeze the geometry at the
					// day it was picked.
					const int owner = indexOf(all, FeatureOps::ExtrudeUpToFaceFeature(p_feature));
					const std::string upToFaceRef
						= FeatureOps::ExtrudeUpToFaceReference(p_feature);
					if (owner >= 0 && !upToFaceRef.empty()) {
						tinyxml2::XMLElement* upTo
							= node->GetDocument()->NewElement(kUpToFace);
						upTo->SetAttribute("feature", owner);
						setText(*upTo, "value", upToFaceRef);
						for (const std::string& name
							: FeatureOps::ExtrudeUpToFaceNames(p_feature)) {
							tinyxml2::XMLElement* nameNode
								= node->GetDocument()->NewElement(kName);
							nameNode->SetText(name.c_str());
							upTo->InsertEndChild(nameNode);
						}
						node->InsertEndChild(upTo);
					}
					else {
						// Only a feature of this body has an index the document
						// can write, and only a pick that was kept as a reference
						// can be resolved again; neither is at hand here.
						CORE_WARN(
							"[MoonDocument] {0} is padded up to a face that was not "
							"picked as a reference of this body; it comes back as a "
							"plain length",
							p_feature.GetName());
					}
				}
			}
			else if (FeatureOps::IsType(p_feature, "RevolveFeature")) {
				// The five values are read from the feature's row under the same keys it
				// keeps them in; the axis is the geometry row (feature/FeatureGeomData.h) and
				// is written as the point and the direction it is, in double precision.
				const Maths::FVector3 origin = FeatureOps::RevolveOrigin(p_feature);
				setValues(*node, "origin", { origin.x, origin.y, origin.z });
				setNumber(*node, "angle", FeatureOps::RevolveAngle(p_feature));
				node->SetAttribute("addSubType", FeatureOps::RevolveAddSubType(p_feature));
				node->SetAttribute("axisType", FeatureOps::RevolveAxisType(p_feature));
				node->SetAttribute("reverse", FeatureOps::RevolveReverse(p_feature) ? 1 : 0);
				const gp_Ax1 axis = FeatureOps::RevolveAxis(p_feature);
				const gp_Pnt location = axis.Location();
				const gp_Dir direction = axis.Direction();
				setValues(*node, "axisLocation", {
					location.X(), location.Y(), location.Z() });
				setValues(*node, "axisDirection", {
					direction.X(), direction.Y(), direction.Z() });
			}
			else if (FeatureOps::IsType(p_feature, "FilletFeature")) {
				// Everything is in the feature's row, under the keys the document writes; the
				// accessors live with the type's operations (FeatureOpsFillet.cpp).
				setNumber(*node, "radius", FeatureOps::FilletRadius(p_feature));
				setNumber(*node, "len", FeatureOps::FilletLen(p_feature));
				node->SetAttribute(
					"useAllEdges", FeatureOps::FilletUseAllEdges(p_feature) ? 1 : 0);
				node->SetAttribute(
					"toolSubtractive", FeatureOps::FilletToolSubtractive(p_feature) ? 1 : 0);
				const Maths::FVector3 origin1 = FeatureOps::FilletOrigin1(p_feature);
				const Maths::FVector3 origin2 = FeatureOps::FilletOrigin2(p_feature);
				const Maths::FVector3 dir1 = FeatureOps::FilletDir1(p_feature);
				const Maths::FVector3 dir2 = FeatureOps::FilletDir2(p_feature);
				setValues(*node, "origin1", { origin1.x, origin1.y, origin1.z });
				setValues(*node, "origin2", { origin2.x, origin2.y, origin2.z });
				setValues(*node, "dir1", { dir1.x, dir1.y, dir1.z });
				setValues(*node, "dir2", { dir2.x, dir2.y, dir2.z });
			}
			else if (FeatureOps::IsType(p_feature, "ChamferFeature")) {
				// Everything is in the feature's row, under the keys the document writes; the
				// accessors live with the type's operations (FeatureOpsChamfer.cpp).
				setNumber(*node, "size", FeatureOps::ChamferSize(p_feature));
				setNumber(*node, "size2", FeatureOps::ChamferSize2(p_feature));
				setNumber(*node, "angle", FeatureOps::ChamferAngle(p_feature));
				setNumber(*node, "len", FeatureOps::ChamferLen(p_feature));
				node->SetAttribute("chamferType", FeatureOps::ChamferType(p_feature));
				node->SetAttribute(
					"flipDirection", FeatureOps::ChamferFlipDirection(p_feature) ? 1 : 0);
				node->SetAttribute(
					"useAllEdges", FeatureOps::ChamferUseAllEdges(p_feature) ? 1 : 0);
				node->SetAttribute(
					"toolSubtractive",
					FeatureOps::ChamferToolSubtractive(p_feature) ? 1 : 0);
				const Maths::FVector3 origin1 = FeatureOps::ChamferOrigin1(p_feature);
				const Maths::FVector3 origin2 = FeatureOps::ChamferOrigin2(p_feature);
				const Maths::FVector3 dir1 = FeatureOps::ChamferDir1(p_feature);
				const Maths::FVector3 dir2 = FeatureOps::ChamferDir2(p_feature);
				setValues(*node, "origin1", { origin1.x, origin1.y, origin1.z });
				setValues(*node, "origin2", { origin2.x, origin2.y, origin2.z });
				setValues(*node, "dir1", { dir1.x, dir1.y, dir1.z });
				setValues(*node, "dir2", { dir2.x, dir2.y, dir2.z });
			}
			else if (FeatureOps::IsType(p_feature, "ThicknessFeature")) {
				// The keys are the ones the feature's row keeps its parameters under
				// (FeatureOpsThickness.cpp), so "what was built" and "what is written"
				// are one set of names, not two (stage S5). The type has no class of its
				// own any more, so it is told apart by the type in its row.
				const FeatureData& data = *p_feature.Data();
				setNumber(*node, "thickNessValue", data.Number("thickNessValue", 0.5));
				setNumber(*node, "scale", data.Number("scale", 1.0));
				node->SetAttribute("mode", data.Integer("mode", 0));
				node->SetAttribute("joinType", data.Integer("joinType", 0));
				node->SetAttribute("reverse", data.Flag("reverse", false) ? 1 : 0);
				node->SetAttribute("intersection", data.Flag("intersection", false) ? 1 : 0);
				const Maths::FVector3 dir
					= data.Vector("dir", Maths::FVector3(0.0f, 0.0f, 1.0f));
				const Maths::FVector3 midPoint
					= data.Vector("midPoint", Maths::FVector3(0.0f, 0.0f, 0.0f));
				setValues(*node, "dir", { dir.x, dir.y, dir.z });
				setValues(*node, "midPoint", { midPoint.x, midPoint.y, midPoint.z });
			}
			else if (FeatureOps::IsType(p_feature, "DatumLineFeature")) {
				// The type has no class of its own any more: the parameters are read off its
				// row (FeatureOpsDatumLine.cpp), under the keys the document writes.
				const FeatureData& data = *p_feature.Data();
				const Maths::FVector3 origin
					= data.Vector("origin", Maths::FVector3(0.0f, 0.0f, 0.0f));
				const Maths::FVector3 direction
					= data.Vector("direction", Maths::FVector3(0.0f, 0.0f, 1.0f));
				setValues(*node, "origin", { origin.x, origin.y, origin.z });
				setValues(*node, "direction", { direction.x, direction.y, direction.z });
				setNumber(*node, "length", data.Number("length", 10.0));
			}
			else if (FeatureOps::IsType(p_feature, "DatumPlaneFeature")) {
				// Everything but the sub-shape references (which travel in the feature's
				// own reference block) is in the feature's row, under the keys the
				// document writes.
				setText(
					*node,
					"mapMode",
					DatumPlaneMapModeName(FeatureOps::DatumPlaneMapModeOf(p_feature)));
				node->SetAttribute(
					"automaticSize",
					FeatureOps::DatumPlaneAutomaticSize(p_feature) ? 1 : 0);
				const Maths::FVector3 offset = FeatureOps::DatumPlaneOffset(p_feature);
				setValues(*node, "offset", { offset.x, offset.y, offset.z });
				setNumber(*node, "rotation", FeatureOps::DatumPlaneRotation(p_feature));
				setNumber(*node, "length", FeatureOps::DatumPlaneLength(p_feature));
				setNumber(*node, "width", FeatureOps::DatumPlaneWidth(p_feature));
				// The placement the attachment last produced: it is what the plane
				// falls back to when a reference cannot be resolved any more.
				const Maths::FVector3 origin = FeatureOps::DatumPlaneOrigin(p_feature);
				const Maths::FVector3 normal = FeatureOps::DatumPlaneNormal(p_feature);
				const Maths::FVector3 xAxis = FeatureOps::DatumPlaneXAxis(p_feature);
				setValues(*node, "origin", { origin.x, origin.y, origin.z });
				setValues(*node, "normal", { normal.x, normal.y, normal.z });
				setValues(*node, "xAxis", { xAxis.x, xAxis.y, xAxis.z });
			}
			else if (FeatureOps::IsType(p_feature, "PipeFeature")) {
				// The four values come from the row; the path is the link row (see
				// FeatureOpsPipe.cpp).
				node->SetAttribute("addSubType", FeatureOps::PipeAddSubType(p_feature));
				setText(*node, "mode", PipeModeName(FeatureOps::PipeModeOf(p_feature)));
				setText(
					*node,
					"transition",
					PipeTransitionName(FeatureOps::PipeTransitionOf(p_feature)));
				const Maths::FVector3 binormal = FeatureOps::PipeBinormal(p_feature);
				setValues(*node, "binormal", { binormal.x, binormal.y, binormal.z });
			}
			else if (FeatureOps::IsType(p_feature, "PolarPatternFeature")) {
				// The five values come from the row, the axis from the geometry row (double
				// precision) and the originals from the link row - see FeatureOpsPolar.cpp.
				const gp_Ax1 axis = FeatureOps::PolarAxis(p_feature);
				const gp_Pnt location = axis.Location();
				const gp_Dir direction = axis.Direction();
				node->SetAttribute("mode", FeatureOps::PolarMode(p_feature));
				node->SetAttribute("axisType", FeatureOps::PolarAxisType(p_feature));
				node->SetAttribute("occurrences", FeatureOps::PolarOccurrences(p_feature));
				node->SetAttribute("reverse", FeatureOps::PolarReverse(p_feature) ? 1 : 0);
				setNumber(*node, "angle", FeatureOps::PolarAngle(p_feature));
				setValues(*node, "axisLocation", {
					location.X(), location.Y(), location.Z() });
				setValues(*node, "axisDirection", {
					direction.X(), direction.Y(), direction.Z() });
				setIndices(*node, "originals", indicesOf(all, GetOriginals(p_feature)));
			}
			else if (FeatureOps::IsType(p_feature, "LinearPatternFeature")) {
				// The eleven values come from the row, the two directions from the geometry
				// row (double precision) and the originals from the link row.
				const gp_Vec direction1 = FeatureOps::LinearDirection(p_feature, 1);
				const gp_Vec direction2 = FeatureOps::LinearDirection(p_feature, 2);
				node->SetAttribute("mode", FeatureOps::LinearMode(p_feature));
				node->SetAttribute("directionType", FeatureOps::LinearDirectionType(p_feature));
				node->SetAttribute("dimensionMode", FeatureOps::LinearDimensionMode(p_feature));
				node->SetAttribute("occurrences", FeatureOps::LinearOccurrences(p_feature));
				node->SetAttribute("reverse", FeatureOps::LinearReverse(p_feature) ? 1 : 0);
				setNumber(*node, "length", FeatureOps::LinearLength(p_feature));
				setValues(*node, "direction", {
					direction1.X(), direction1.Y(), direction1.Z() });
				node->SetAttribute(
					"directionType2", FeatureOps::LinearDirectionType2(p_feature));
				node->SetAttribute(
					"dimensionMode2", FeatureOps::LinearDimensionMode2(p_feature));
				node->SetAttribute("occurrences2", FeatureOps::LinearOccurrences2(p_feature));
				node->SetAttribute("reverse2", FeatureOps::LinearReverse2(p_feature) ? 1 : 0);
				setNumber(*node, "length2", FeatureOps::LinearLength2(p_feature));
				setValues(*node, "direction2", {
					direction2.X(), direction2.Y(), direction2.Z() });
				setIndices(*node, "originals", indicesOf(all, GetOriginals(p_feature)));
			}
			else if (FeatureOps::IsType(p_feature, "MirrorFeature")) {
				// The two modes are read from the row, the plane from the geometry row
				// (double precision) and the originals are a link - see FeatureOpsMirror.cpp.
				const gp_Ax2 plane = FeatureOps::MirrorPlane(p_feature);
				const gp_Pnt location = plane.Location();
				const gp_Dir direction = plane.Direction();
				node->SetAttribute("mode", FeatureOps::MirrorMode(p_feature));
				node->SetAttribute("planeType", FeatureOps::MirrorPlaneType(p_feature));
				setValues(*node, "planeLocation", {
					location.X(), location.Y(), location.Z() });
				setValues(*node, "planeDirection", {
					direction.X(), direction.Y(), direction.Z() });
				setIndices(*node, "originals", indicesOf(all, GetOriginals(p_feature)));
			}
			else if (FeatureOps::IsType(p_feature, "LoftFeature")) {
				// Everything is in the feature's row: the three values below, and the
				// sections, which are written as the links they are (see FeatureLinks).
				const FeatureData& data = *p_feature.Data();
				node->SetAttribute("addSubType", data.Integer("addSubType", 0));
				node->SetAttribute("ruled", data.Flag("ruled", false) ? 1 : 0);
				node->SetAttribute("closed", data.Flag("closed", false) ? 1 : 0);
				// The sections are links like a pattern's instances: the indices they
				// have in the chain of this body. Their references - a section picked as
				// a face or an edge of its shape - travel in the feature's own reference
				// block, the way a pipe's path does.
				setIndices(*node, "sections", indicesOf(all, GetSections(p_feature)));
			}
			else if (FeatureOps::IsType(p_feature, "HelixFeature")) {
				// Everything but the datum line the axis may come from (a link, written as
				// an index below) is in the feature's row, under the keys the document
				// writes.
				node->SetAttribute("addSubType", FeatureOps::HelixAddSubType(p_feature));
				setText(*node, "axisMode",
					HelixAxisModeName(FeatureOps::HelixAxisModeOf(p_feature)));
				setText(*node, "mode", HelixModeName(FeatureOps::HelixModeOf(p_feature)));
				setNumber(*node, "pitch", FeatureOps::HelixPitch(p_feature));
				setNumber(*node, "height", FeatureOps::HelixHeight(p_feature));
				setNumber(*node, "turns", FeatureOps::HelixTurns(p_feature));
				setNumber(*node, "angle", FeatureOps::HelixAngle(p_feature));
				setNumber(*node, "growth", FeatureOps::HelixGrowth(p_feature));
				node->SetAttribute(
					"leftHanded", FeatureOps::HelixLeftHanded(p_feature) ? 1 : 0);
				node->SetAttribute(
					"reversed", FeatureOps::HelixReversed(p_feature) ? 1 : 0);
				// The axis is a link while a datum line was given for it - and the place
				// it ended up on is written either way, so a helix whose axis was taken
				// from its own profile comes back on the same one.
				node->SetAttribute(
					"axis", indexOf(all, FeatureOps::HelixAxisFeature(p_feature)));
				const Maths::FVector3 axisBase = FeatureOps::HelixAxisBase(p_feature);
				const Maths::FVector3 axisDirection
					= FeatureOps::HelixAxisDirection(p_feature);
				setValues(*node, "axisBase", {
					axisBase.x, axisBase.y, axisBase.z });
				setValues(*node, "axisDir", {
					axisDirection.x, axisDirection.y, axisDirection.z });
			}
			p_parent.InsertEndChild(node);
		}

		bool readParameters(const tinyxml2::XMLElement& p_node, Feature& p_feature)
		{
			const tinyxml2::XMLElement* node = p_node.FirstChildElement(kParameters);
			if (node == nullptr) {
				return true;  // nothing stored: the feature keeps its defaults
			}
			if (FeatureOps::IsType(p_feature, "LoftFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row.
				FeatureData& data = *p_feature.Data();
				data.SetInteger(
					"addSubType", getInt(*node, "addSubType", data.Integer("addSubType", 0)));
				data.SetFlag("ruled", getFlag(*node, "ruled", data.Flag("ruled", false)));
				data.SetFlag("closed", getFlag(*node, "closed", data.Flag("closed", false)));
				// The sections themselves are links: they are put in place by the second
				// pass of the body, where the base, the profile and a pipe's path are
				// linked up as well.
				return true;
			}
			if (FeatureOps::IsType(p_feature, "HelixFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row.
				FeatureOps::SetHelixAddSubType(p_feature,
					getInt(*node, "addSubType", FeatureOps::HelixAddSubType(p_feature)));
				const HelixAxisMode axisMode = FeatureOps::HelixAxisModeOf(p_feature);
				FeatureOps::SetHelixAxisMode(p_feature, HelixAxisModeFromName(
					getText(*node, "axisMode", HelixAxisModeName(axisMode)), axisMode));
				const HelixMode mode = FeatureOps::HelixModeOf(p_feature);
				FeatureOps::SetHelixMode(p_feature, HelixModeFromName(
					getText(*node, "mode", HelixModeName(mode)), mode));
				FeatureOps::SetHelixPitch(p_feature,
					getNumber(*node, "pitch", FeatureOps::HelixPitch(p_feature)));
				FeatureOps::SetHelixHeight(p_feature,
					getNumber(*node, "height", FeatureOps::HelixHeight(p_feature)));
				FeatureOps::SetHelixTurns(p_feature,
					getNumber(*node, "turns", FeatureOps::HelixTurns(p_feature)));
				FeatureOps::SetHelixAngle(p_feature,
					getNumber(*node, "angle", FeatureOps::HelixAngle(p_feature)));
				FeatureOps::SetHelixGrowth(p_feature,
					getNumber(*node, "growth", FeatureOps::HelixGrowth(p_feature)));
				FeatureOps::SetHelixLeftHanded(p_feature,
					getFlag(*node, "leftHanded", FeatureOps::HelixLeftHanded(p_feature)));
				FeatureOps::SetHelixReversed(p_feature,
					getFlag(*node, "reversed", FeatureOps::HelixReversed(p_feature)));
				const std::vector<double> base = getValues(*node, "axisBase");
				if (base.size() >= 3) {
					FeatureOps::SetHelixAxisBase(p_feature, Maths::FVector3(
						static_cast<float>(base[0]),
						static_cast<float>(base[1]),
						static_cast<float>(base[2])));
				}
				const std::vector<double> direction = getValues(*node, "axisDir");
				if (direction.size() >= 3) {
					FeatureOps::SetHelixAxisDirection(p_feature, Maths::FVector3(
						static_cast<float>(direction[0]),
						static_cast<float>(direction[1]),
						static_cast<float>(direction[2])));
				}
				return true;
			}
			if (FeatureOps::IsType(p_feature, "SketcherFeature")) {
				// The curves and constraints live inside the <Sketch> node, one level
				// below <Parameters>: reading them off the parameters node itself finds
				// nothing at all, which is how a sketch comes back empty.
				const tinyxml2::XMLElement* sketchNode = node->FirstChildElement(kSketch);
				return sketchNode != nullptr
					? readSketch(*sketchNode, FeatureOps::SketcherObjectOf(p_feature))
					: true;
			}
			if (FeatureOps::IsType(p_feature, "ExtrudeFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row.
				FeatureOps::SetExtrudeLengthForward(p_feature, static_cast<float>(
					getNumber(*node, "lengthForward",
						FeatureOps::ExtrudeLengthForward(p_feature))));
				FeatureOps::SetExtrudeAngleForward(p_feature,
					getNumber(*node, "angleForward",
						FeatureOps::ExtrudeAngleForward(p_feature)));
				FeatureOps::SetExtrudeLengthRev(p_feature,
					getNumber(*node, "lengthRev", FeatureOps::ExtrudeLengthRev(p_feature)));
				FeatureOps::SetExtrudeAngleRev(p_feature,
					getNumber(*node, "angleRev", FeatureOps::ExtrudeAngleRev(p_feature)));
				const std::vector<double> direction = getValues(*node, "finalDir");
				if (direction.size() >= 3) {
					FeatureOps::SetExtrudeDirection(p_feature,
						gp_Vec(direction[0], direction[1], direction[2]));
				}
				FeatureOps::SetExtrudeDirType(p_feature,
					getInt(*node, "dirType", FeatureOps::ExtrudeDirType(p_feature)));
				FeatureOps::SetExtrudeTypeOf(p_feature,
					getInt(*node, "extrudeType", FeatureOps::ExtrudeTypeOf(p_feature)));
				FeatureOps::SetExtrudeAddSubType(p_feature,
					getInt(*node, "addSubType", FeatureOps::ExtrudeAddSubType(p_feature)));
				return true;
			}
			if (FeatureOps::IsType(p_feature, "RevolveFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row.
				const std::vector<double> origin = getValues(*node, "origin");
				if (origin.size() >= 3) {
					FeatureOps::SetRevolveOrigin(p_feature, Maths::FVector3(
						static_cast<float>(origin[0]),
						static_cast<float>(origin[1]),
						static_cast<float>(origin[2])));
				}
				FeatureOps::SetRevolveAngle(p_feature, static_cast<float>(
					getNumber(*node, "angle", FeatureOps::RevolveAngle(p_feature))));
				FeatureOps::SetRevolveAddSubType(p_feature,
					getInt(*node, "addSubType", FeatureOps::RevolveAddSubType(p_feature)));
				FeatureOps::SetRevolveAxisType(p_feature,
					getInt(*node, "axisType", FeatureOps::RevolveAxisType(p_feature)));
				FeatureOps::SetRevolveReverse(p_feature,
					getFlag(*node, "reverse", FeatureOps::RevolveReverse(p_feature)));
				const std::vector<double> location = getValues(*node, "axisLocation");
				const std::vector<double> direction = getValues(*node, "axisDirection");
				if (location.size() >= 3 && direction.size() >= 3) {
					FeatureOps::SetRevolveAxis(p_feature, gp_Ax1(
						gp_Pnt(location[0], location[1], location[2]),
						gp_Dir(direction[0], direction[1], direction[2])));
				}
				return true;
			}
			if (FeatureOps::IsType(p_feature, "FilletFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row.
				FeatureOps::SetFilletRadius(p_feature, static_cast<float>(
					getNumber(*node, "radius", FeatureOps::FilletRadius(p_feature))));
				FeatureOps::SetFilletLen(p_feature, static_cast<float>(
					getNumber(*node, "len", FeatureOps::FilletLen(p_feature))));
				FeatureOps::SetFilletUseAllEdges(p_feature,
					getFlag(*node, "useAllEdges", FeatureOps::FilletUseAllEdges(p_feature)));
				FeatureOps::SetFilletToolSubtractive(p_feature,
					getFlag(*node, "toolSubtractive",
						FeatureOps::FilletToolSubtractive(p_feature)));
				const std::vector<double> origin1 = getValues(*node, "origin1");
				if (origin1.size() >= 3) {
					FeatureOps::SetFilletOrigin1(p_feature, Maths::FVector3(
						static_cast<float>(origin1[0]),
						static_cast<float>(origin1[1]),
						static_cast<float>(origin1[2])));
				}
				const std::vector<double> origin2 = getValues(*node, "origin2");
				if (origin2.size() >= 3) {
					FeatureOps::SetFilletOrigin2(p_feature, Maths::FVector3(
						static_cast<float>(origin2[0]),
						static_cast<float>(origin2[1]),
						static_cast<float>(origin2[2])));
				}
				const std::vector<double> dir1 = getValues(*node, "dir1");
				if (dir1.size() >= 3) {
					FeatureOps::SetFilletDir1(p_feature, Maths::FVector3(
						static_cast<float>(dir1[0]),
						static_cast<float>(dir1[1]),
						static_cast<float>(dir1[2])));
				}
				const std::vector<double> dir2 = getValues(*node, "dir2");
				if (dir2.size() >= 3) {
					FeatureOps::SetFilletDir2(p_feature, Maths::FVector3(
						static_cast<float>(dir2[0]),
						static_cast<float>(dir2[1]),
						static_cast<float>(dir2[2])));
				}
				return true;
			}
			if (FeatureOps::IsType(p_feature, "ChamferFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row.
				FeatureOps::SetChamferSize(p_feature, static_cast<float>(
					getNumber(*node, "size", FeatureOps::ChamferSize(p_feature))));
				FeatureOps::SetChamferSize2(p_feature, static_cast<float>(
					getNumber(*node, "size2", FeatureOps::ChamferSize2(p_feature))));
				FeatureOps::SetChamferAngle(p_feature, static_cast<float>(
					getNumber(*node, "angle", FeatureOps::ChamferAngle(p_feature))));
				FeatureOps::SetChamferLen(p_feature, static_cast<float>(
					getNumber(*node, "len", FeatureOps::ChamferLen(p_feature))));
				FeatureOps::SetChamferType(p_feature,
					getInt(*node, "chamferType", FeatureOps::ChamferType(p_feature)));
				FeatureOps::SetChamferFlipDirection(p_feature,
					getFlag(*node, "flipDirection",
						FeatureOps::ChamferFlipDirection(p_feature)));
				FeatureOps::SetChamferUseAllEdges(p_feature,
					getFlag(*node, "useAllEdges",
						FeatureOps::ChamferUseAllEdges(p_feature)));
				FeatureOps::SetChamferToolSubtractive(p_feature,
					getFlag(*node, "toolSubtractive",
						FeatureOps::ChamferToolSubtractive(p_feature)));
				const std::vector<double> origin1 = getValues(*node, "origin1");
				if (origin1.size() >= 3) {
					FeatureOps::SetChamferOrigin1(p_feature, Maths::FVector3(
						static_cast<float>(origin1[0]),
						static_cast<float>(origin1[1]),
						static_cast<float>(origin1[2])));
				}
				const std::vector<double> origin2 = getValues(*node, "origin2");
				if (origin2.size() >= 3) {
					FeatureOps::SetChamferOrigin2(p_feature, Maths::FVector3(
						static_cast<float>(origin2[0]),
						static_cast<float>(origin2[1]),
						static_cast<float>(origin2[2])));
				}
				const std::vector<double> dir1 = getValues(*node, "dir1");
				if (dir1.size() >= 3) {
					FeatureOps::SetChamferDir1(p_feature, Maths::FVector3(
						static_cast<float>(dir1[0]),
						static_cast<float>(dir1[1]),
						static_cast<float>(dir1[2])));
				}
				const std::vector<double> dir2 = getValues(*node, "dir2");
				if (dir2.size() >= 3) {
					FeatureOps::SetChamferDir2(p_feature, Maths::FVector3(
						static_cast<float>(dir2[0]),
						static_cast<float>(dir2[1]),
						static_cast<float>(dir2[2])));
				}
				return true;
			}
			if (FeatureOps::IsType(p_feature, "ThicknessFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row, so the panel always has a value.
				FeatureData& data = *p_feature.Data();
				data.SetNumber(
					"thickNessValue",
					getNumber(*node, "thickNessValue", data.Number("thickNessValue", 0.5)));
				data.SetNumber("scale", getNumber(*node, "scale", data.Number("scale", 1.0)));
				data.SetInteger("mode", getInt(*node, "mode", data.Integer("mode", 0)));
				data.SetInteger(
					"joinType", getInt(*node, "joinType", data.Integer("joinType", 0)));
				data.SetFlag("reverse", getFlag(*node, "reverse", data.Flag("reverse", false)));
				data.SetFlag(
					"intersection",
					getFlag(*node, "intersection", data.Flag("intersection", false)));
				const std::vector<double> dir = getValues(*node, "dir");
				if (dir.size() >= 3) {
					data.SetVector("dir", Maths::FVector3(
						static_cast<float>(dir[0]),
						static_cast<float>(dir[1]),
						static_cast<float>(dir[2])));
				}
				const std::vector<double> midPoint = getValues(*node, "midPoint");
				if (midPoint.size() >= 3) {
					data.SetVector("midPoint", Maths::FVector3(
						static_cast<float>(midPoint[0]),
						static_cast<float>(midPoint[1]),
						static_cast<float>(midPoint[2])));
				}
				return true;
			}
			if (FeatureOps::IsType(p_feature, "DatumLineFeature")) {
				FeatureData& data = *p_feature.Data();
				const std::vector<double> origin = getValues(*node, "origin");
				const std::vector<double> direction = getValues(*node, "direction");
				if (origin.size() >= 3) {
					data.SetVector(
						"origin", Maths::FVector3(origin[0], origin[1], origin[2]));
				}
				if (direction.size() >= 3) {
					data.SetVector(
						"direction", Maths::FVector3(direction[0], direction[1], direction[2]));
				}
				data.SetNumber("length", getNumber(*node, "length", data.Number("length", 10.0)));
				return true;
			}
			if (FeatureOps::IsType(p_feature, "DatumPlaneFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row. These are Maths::FVector3, so they
				// go through the same list the datum line's origin and direction are read
				// from; a node without them leaves the value the row already holds.
				const auto readPlaneVector = [&](const char* p_name, Maths::FVector3& p_target) {
					const std::vector<double> values = getValues(*node, p_name);
					if (values.size() >= 3) {
						p_target = Maths::FVector3(
							static_cast<float>(values[0]),
							static_cast<float>(values[1]),
							static_cast<float>(values[2]));
					}
					};
				const DatumPlaneMapMode mapMode = FeatureOps::DatumPlaneMapModeOf(p_feature);
				FeatureOps::SetDatumPlaneMapMode(p_feature,
					DatumPlaneMapModeFromName(
						getText(*node, "mapMode", DatumPlaneMapModeName(mapMode)),
						mapMode));
				FeatureOps::SetDatumPlaneAutomaticSize(p_feature,
					getFlag(*node, "automaticSize",
						FeatureOps::DatumPlaneAutomaticSize(p_feature)));
				Maths::FVector3 offset = FeatureOps::DatumPlaneOffset(p_feature);
				readPlaneVector("offset", offset);
				FeatureOps::SetDatumPlaneOffset(p_feature, offset);
				FeatureOps::SetDatumPlaneRotation(p_feature, static_cast<float>(
					getNumber(*node, "rotation", FeatureOps::DatumPlaneRotation(p_feature))));
				FeatureOps::SetDatumPlaneLength(p_feature, static_cast<float>(
					getNumber(*node, "length", FeatureOps::DatumPlaneLength(p_feature))));
				FeatureOps::SetDatumPlaneWidth(p_feature, static_cast<float>(
					getNumber(*node, "width", FeatureOps::DatumPlaneWidth(p_feature))));
				Maths::FVector3 origin = FeatureOps::DatumPlaneOrigin(p_feature);
				readPlaneVector("origin", origin);
				FeatureOps::SetDatumPlaneOrigin(p_feature, origin);
				Maths::FVector3 normal = FeatureOps::DatumPlaneNormal(p_feature);
				readPlaneVector("normal", normal);
				FeatureOps::SetDatumPlaneNormal(p_feature, normal);
				Maths::FVector3 xAxis = FeatureOps::DatumPlaneXAxis(p_feature);
				readPlaneVector("xAxis", xAxis);
				FeatureOps::SetDatumPlaneXAxis(p_feature, xAxis);
				return true;
			}
			if (FeatureOps::IsType(p_feature, "PipeFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row.
				FeatureOps::SetPipeAddSubType(p_feature,
					getInt(*node, "addSubType", FeatureOps::PipeAddSubType(p_feature)));
				const PipeMode mode = FeatureOps::PipeModeOf(p_feature);
				FeatureOps::SetPipeMode(p_feature, PipeModeFromName(
					getText(*node, "mode", PipeModeName(mode)), mode));
				const PipeTransition transition = FeatureOps::PipeTransitionOf(p_feature);
				FeatureOps::SetPipeTransition(p_feature, PipeTransitionFromName(
					getText(*node, "transition", PipeTransitionName(transition)),
					transition));
				const std::vector<double> binormal = getValues(*node, "binormal");
				if (binormal.size() >= 3) {
					FeatureOps::SetPipeBinormal(p_feature, Maths::FVector3(
						static_cast<float>(binormal[0]),
						static_cast<float>(binormal[1]),
						static_cast<float>(binormal[2])));
				}
				return true;
			}
			if (FeatureOps::IsType(p_feature, "PolarPatternFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row.
				FeatureOps::SetPolarMode(p_feature,
					getInt(*node, "mode", FeatureOps::PolarMode(p_feature)));
				FeatureOps::SetPolarAxisType(p_feature,
					getInt(*node, "axisType", FeatureOps::PolarAxisType(p_feature)));
				FeatureOps::SetPolarOccurrences(p_feature,
					getInt(*node, "occurrences", FeatureOps::PolarOccurrences(p_feature)));
				FeatureOps::SetPolarReverse(p_feature,
					getFlag(*node, "reverse", FeatureOps::PolarReverse(p_feature)));
				FeatureOps::SetPolarAngle(p_feature, static_cast<float>(
					getNumber(*node, "angle", FeatureOps::PolarAngle(p_feature))));
				const std::vector<double> location = getValues(*node, "axisLocation");
				const std::vector<double> direction = getValues(*node, "axisDirection");
				if (location.size() >= 3 && direction.size() >= 3) {
					FeatureOps::SetPolarAxis(p_feature, gp_Ax1(
						gp_Pnt(location[0], location[1], location[2]),
						gp_Dir(direction[0], direction[1], direction[2])));
				}
				return true;
			}
			if (FeatureOps::IsType(p_feature, "LinearPatternFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row.
				FeatureOps::SetLinearMode(p_feature,
					getInt(*node, "mode", FeatureOps::LinearMode(p_feature)));
				FeatureOps::SetLinearDirectionType(p_feature, getInt(
					*node, "directionType", FeatureOps::LinearDirectionType(p_feature)));
				FeatureOps::SetLinearDimensionMode(p_feature, getInt(
					*node, "dimensionMode", FeatureOps::LinearDimensionMode(p_feature)));
				FeatureOps::SetLinearOccurrences(p_feature,
					getInt(*node, "occurrences", FeatureOps::LinearOccurrences(p_feature)));
				FeatureOps::SetLinearReverse(p_feature,
					getFlag(*node, "reverse", FeatureOps::LinearReverse(p_feature)));
				FeatureOps::SetLinearLength(p_feature, static_cast<float>(
					getNumber(*node, "length", FeatureOps::LinearLength(p_feature))));
				const std::vector<double> direction = getValues(*node, "direction");
				if (direction.size() >= 3) {
					FeatureOps::SetLinearDirection(p_feature, 1,
						gp_Dir(direction[0], direction[1], direction[2]));
				}
				FeatureOps::SetLinearDirectionType2(p_feature, getInt(
					*node, "directionType2", FeatureOps::LinearDirectionType2(p_feature)));
				FeatureOps::SetLinearDimensionMode2(p_feature, getInt(
					*node, "dimensionMode2", FeatureOps::LinearDimensionMode2(p_feature)));
				FeatureOps::SetLinearOccurrences2(p_feature,
					getInt(*node, "occurrences2", FeatureOps::LinearOccurrences2(p_feature)));
				FeatureOps::SetLinearReverse2(p_feature,
					getFlag(*node, "reverse2", FeatureOps::LinearReverse2(p_feature)));
				FeatureOps::SetLinearLength2(p_feature, static_cast<float>(
					getNumber(*node, "length2", FeatureOps::LinearLength2(p_feature))));
				const std::vector<double> direction2 = getValues(*node, "direction2");
				if (direction2.size() >= 3) {
					FeatureOps::SetLinearDirection(p_feature, 2,
						gp_Dir(direction2[0], direction2[1], direction2[2]));
				}
				return true;
			}
			if (FeatureOps::IsType(p_feature, "MirrorFeature")) {
				// A node of an older document that does not carry one of these keeps the
				// default the constructor put in the row. The originals are a link and
				// are put in place by the second pass of the body.
				FeatureOps::SetMirrorMode(p_feature,
					getInt(*node, "mode", FeatureOps::MirrorMode(p_feature)));
				FeatureOps::SetMirrorPlaneType(p_feature,
					getInt(*node, "planeType", FeatureOps::MirrorPlaneType(p_feature)));
				const std::vector<double> location = getValues(*node, "planeLocation");
				const std::vector<double> direction = getValues(*node, "planeDirection");
				if (location.size() >= 3 && direction.size() >= 3) {
					FeatureOps::SetMirrorPlane(p_feature, gp_Ax2(
						gp_Pnt(location[0], location[1], location[2]),
						gp_Dir(direction[0], direction[1], direction[2])));
				}
				return true;
			}
			return true;
		}

		void writeFeature(
			tinyxml2::XMLElement& p_parent,
			Feature& p_feature,
			const std::vector<Feature*>& p_features
		)
		{
			const char* type = FeatureTypeOf(&p_feature);
			if (type == nullptr) {
				CORE_WARN(
					"[MoonDocument] {0} has no document type; it is left out of the file",
					p_feature.GetName());
				return;
			}
			tinyxml2::XMLElement* node = p_parent.GetDocument()->NewElement(kFeature);
			node->SetAttribute("type", type);
			node->SetAttribute("name", p_feature.GetName().c_str());
			node->SetAttribute("tag", p_feature.GetTag().c_str());
			node->SetAttribute("base", indexOf(p_features, p_feature.getBaseFeature()));
			// The profile is a link every feature with one has, whether it is a class of its own
			// or (since stage S5) a plain feature whose type is in its row: read it through the
			// link row, not through a cast to FeatureBaseProfile.
			node->SetAttribute(
				"profile", indexOf(p_features, GetProfile(p_feature)));
			if (FeatureOps::IsType(p_feature, "PipeFeature")) {
				// The path lives in another feature, so it is a link like the base and
				// the profile - and it is written where the loader reads it from. It
				// used to go into <Parameters>, the block of the feature's own values,
				// while the loader looked for the attribute on the feature element:
				// a pipe came back without its path.
				node->SetAttribute(
					"spine", indexOf(p_features, FeatureOps::PipeSpine(p_feature)));
			}
			// The shape of a shape feature is not something a document can write: what is
			// written for one is where the shape was read from, and the feature reads that
			// file again when the document is opened (see Feature::execute). Only an
			// imported feature carries a path; every other one writes nothing.
			if (!p_feature.GetSourcePath().empty()) {
				node->SetAttribute("source", p_feature.GetSourcePath().c_str());
			}
			// What the tree view's eye switched off is part of the document: a feature is
			// hidden with its own flag, and everything under it (the render anchors and
			// the topology actors) by name. Those hang under the actor the entity is drawn
			// through, which is what asks for them now (feature/FeatureOps.h).
			node->SetAttribute("active", p_feature.IsSelfActive() ? 1 : 0);
			std::vector<std::string> hidden;
			if (Core::SceneSystem::Scene* scene = p_feature.GetScene()) {
				collectHiddenActors(*scene, p_feature.GetEntity(), hidden);
			}
			if (!hidden.empty()) {
				tinyxml2::XMLElement* hosts =
					p_parent.GetDocument()->NewElement(kHidden);
				for (const std::string& name : hidden) {
					tinyxml2::XMLElement* actor = p_parent.GetDocument()->NewElement(kActor);
					actor->SetAttribute("name", name.c_str());
					hosts->InsertEndChild(actor);
				}
				node->InsertEndChild(hosts);
			}
			writePose(*node, p_feature);
			writeReferences(*node, p_feature);
			writeParameters(*node, p_feature);
			// The colour the shape is drawn with: part of the feature, so it goes into
			// the document, and it is left out while the shape wears the white every
			// shape is made with (see writeColor).
			writeColor(*node, p_feature);
			p_parent.InsertEndChild(node);
		}
	}

	/** Builds one body from its <Body> element: the features, the links between them and
	 * their visibility. The body it fills has to be the active one - a feature lists
	 * itself in the body that is active when it was made.
	 * @return false when the element names a feature this build does not know, or one
	 * whose parameters cannot be read: the caller takes the body back out then. */
	bool readBody(const tinyxml2::XMLElement& p_node)
	{
		// First pass: build every feature with its own parameters. Nothing is executed
		// yet, because a feature's links may name features that appear later in the list.
		std::vector<Feature*> features;
		std::vector<int> baseIndices;
		std::vector<int> profileIndices;
		std::vector<int> spineIndices;
		std::vector<std::vector<int>> originalIndices;
		std::vector<std::vector<int>> sectionIndices;
		std::vector<int> axisIndices;
		std::vector<StoredUpToFace> upToFaceRefs;
		std::vector<bool> activeFlags;
		std::vector<std::vector<std::string>> hiddenNames;
		for (const tinyxml2::XMLElement* node = p_node.FirstChildElement(kFeature);
			node != nullptr;
			node = node->NextSiblingElement(kFeature)) {
			const std::string type = getText(*node, "type");
			const std::string name = getText(*node, "name", "feature");
			Feature* feature = createFeature(
				type, name, getText(*node, "tag", "Feature"), getInt(*node, "addSubType", 0));
			if (feature == nullptr) {
				CORE_ERROR("[MoonDocument] a '{0}' feature is not known to this build", type);
				return false;
			}
			features.push_back(feature);  // from here on it is dropped with the rest
			// The identity goes to the scene's row, by entity (feature/FeatureOps.h): the same
			// place Actor::SetName/SetTag wrote, but the file does not have to care whether a
			// feature is an actor any more.
			FeatureOps::SetFeatureName(*feature, name);
			FeatureOps::SetFeatureTag(
				*feature, getText(*node, "tag", FeatureOps::FeatureTag(*feature).c_str()));
			// A shape on its own carries the file it was read from - the file is all the
			// document has of its shape, and the feature reads it again when it is built.
			// Every feature takes the attribute; only an imported one ever has one.
			feature->SetSourcePath(getText(*node, "source", ""));
			readPose(*node, *feature);
			readReferences(*node, *feature);
			if (!readParameters(*node, *feature)) {
				return false;
			}
			// A colour the file carries is put back on the shape, which lands it on the
			// material the feature was made with (see CTopoShape::SetColor).
			readColor(*node, *feature);
			baseIndices.push_back(getInt(*node, "base", -1));
			profileIndices.push_back(getInt(*node, "profile", -1));
			// The path of a pipe is a link, i.e. an index on the feature element - but
			// a document written before that was so carries it in its <Parameters>
			// block, and it is read from there rather than losing the path.
			int spineIndex = getInt(*node, "spine", -1);
			if (spineIndex < 0) {
				if (const tinyxml2::XMLElement* parameters
					= node->FirstChildElement(kParameters)) {
					spineIndex = getInt(*parameters, "spine", -1);
				}
			}
			spineIndices.push_back(spineIndex);
			upToFaceRefs.push_back(readUpToFace(*node));
			activeFlags.push_back(getFlag(*node, "active", true));
			std::vector<std::string> hidden;
			if (const tinyxml2::XMLElement* hosts = node->FirstChildElement(kHidden)) {
				for (const tinyxml2::XMLElement* actor = hosts->FirstChildElement(kActor);
					actor != nullptr;
					actor = actor->NextSiblingElement(kActor)) {
					hidden.push_back(getText(*actor, "name"));
				}
			}
			hiddenNames.push_back(std::move(hidden));
			const tinyxml2::XMLElement* parameters = node->FirstChildElement(kParameters);
			originalIndices.push_back(
				parameters != nullptr ? getIndices(*parameters, "originals") : std::vector<int>());
			// A loft's sections are links of their own (the profile is one of them and
			// travels as the profile), and a helix may name the datum line its axis is.
			sectionIndices.push_back(
				parameters != nullptr ? getIndices(*parameters, "sections") : std::vector<int>());
			axisIndices.push_back(parameters != nullptr ? getInt(*parameters, "axis", -1) : -1);
		}

		// Second pass: the links, now that every feature exists.
		for (int i = 0; i < static_cast<int>(features.size()); ++i) {
			Feature* feature = features[i];
			feature->setBaseFeature(at(features, baseIndices[i]));
			// The profile again: through the link, so a feature that is a plain row-based one
			// (every type ported in stage S5) gets its profile back as well.
			SetProfile(*feature,
				at(features, profileIndices[i]));
			if (FeatureOps::IsType(*feature, "PipeFeature")) {
				// Through the setter: it keeps the feature's link row in step as well.
				FeatureOps::SetPipeSpine(*feature, at(features, spineIndices[i]));
			}
			if (FeatureOps::IsType(*feature, "LoftFeature")) {
				std::vector<Feature*> sections;
				for (const int index : sectionIndices[i]) {
					if (Feature* section = at(features, index)) {
						sections.push_back(section);
					}
				}
				// The sections are a link in a row of its own (SectionsData); the class that
				// used to keep them is gone, so they are written through the row.
				SetSections(*feature, sections);
			}
			if (FeatureOps::IsType(*feature, "HelixFeature")) {
				// Through the setter, which keeps the link row (AxisLinkData) in step.
				FeatureOps::SetHelixAxisFeature(
					*feature, at(features, axisIndices[i]));
			}
			if (FeatureOps::IsType(*feature, "ExtrudeFeature")) {
				const StoredUpToFace& upTo = upToFaceRefs[i];
				if (Feature* target = at(features, upTo.feature)) {
					if (target == feature) {
						// A face picked on the feature itself (which is what a pad
						// that was already built and edited offers to the pick) is
						// only meaningful as the matching face of the shape below;
						// execute() takes it there.
						CORE_INFO(
							"[MoonDocument] {0}: the face '{1}' was picked on the "
							"feature itself, it is taken from the shape below",
							feature->GetName(),
							upTo.value);
					}
					// Through the setter: it keeps the feature's reference row
					// (UpToFaceData) in step as well.
					FeatureOps::SetExtrudeUpToFaceTarget(
						*feature, target, upTo.value, upTo.names);
				}
			}
			std::vector<Feature*> originals;
			for (const int index : originalIndices[i]) {
				if (Feature* original = at(features, index)) {
					originals.push_back(original);
				}
			}
			// Through the setters: each keeps its feature's link row (RepeatData) in step,
			// so the whole-feature mirror below only has to cover the rest.
			if (FeatureOps::IsType(*feature, "PolarPatternFeature")) {
				// The circular pattern has no class of its own any more either.
				SetOriginals(*feature, originals);
			}
			else if (FeatureOps::IsType(*feature, "LinearPatternFeature")) {
				// The linear pattern has no class of its own any more either.
				SetOriginals(*feature, originals);
			}
			else if (FeatureOps::IsType(*feature, "MirrorFeature")) {
				// The mirror has no class of its own any more: its originals are the link row.
				SetOriginals(*feature, originals);
			}
			// The links of this feature were just put in place: their rows follow. It does
			// nothing for a feature that has none of them.
			MirrorLinks(*feature);
		}

		// The sketches of this body go into the manager before its chain is built: the
		// drawing tools reach a sketch through it, and a tool that asks while the chain is
		// being built would otherwise find nothing. The sketches of the bodies that were
		// up before leave the manager once the whole document has been read.
		for (Feature* feature : features) {
			if (FeatureOps::IsType(*feature, "SketcherFeature")) {
				SketcherObjManager::instance().addSketcherFeature(feature);
			}
		}
		for (Feature* feature : features) {
			// A feature that throws must not take the load with it. The chain is
			// rebuilt by walking the links rather than in this order, so a feature can
			// be asked to build before the shape it needs exists, and both the kernel
			// (Standard_Failure) and the reference lookup (Base::Exception, which is
			// not a Standard_Failure) report that by throwing. The build fails, the
			// feature is reported, and the rest of the document is still read.
			bool built = false;
			try {
				// Through the operation table, not the virtual: the dispatch of a feature's
				// operation has one home (feature/FeatureOps.h).
				built = FeatureOps::Execute(*feature);
			}
			catch (const Base::Exception& e) {
				CORE_ERROR("[MoonDocument] {0}: {1}", feature->GetName(), e.what());
			}
			catch (Standard_Failure& e) {
				CORE_ERROR(
					"[MoonDocument] {0}: {1}",
					feature->GetName(),
					e.GetMessageString());
			}
			if (!built) {
				CORE_ERROR("[MoonDocument] {0} could not be built", feature->GetName());
			}
			try {
				feature->makeDone();
			}
			catch (const Base::Exception& e) {
				CORE_ERROR("[MoonDocument] {0}: {1}", feature->GetName(), e.what());
			}
			catch (Standard_Failure& e) {
				CORE_ERROR(
					"[MoonDocument] {0}: {1}",
					feature->GetName(),
					e.GetMessageString());
			}
		}

		// The visibility comes last: the actors below a feature - the render anchors and
		// the topology ones - are only there once the feature was discretized, and it is
		// those the eye switches off.
		for (int i = 0; i < static_cast<int>(features.size()); ++i) {
			Feature* feature = features[i];
			feature->SetActive(activeFlags[i]);
			// The names are the children of the entity's render object, resolved through the rows.
			Core::SceneSystem::Scene* anchorScene = feature->GetScene();
			for (const std::string& name : hiddenNames[i]) {
				if (anchorScene == nullptr) {
					break;
				}
				const ::Ecs::Entity host = findChildEntity(*anchorScene, feature->GetEntity(), name);
				if (!host.isNull()) {
					::Ecs::SetActiveRecursive(*anchorScene, host, false);
				}
			}
		}
		return true;
	}

	void MoonDocument::writeBody(tinyxml2::XMLElement& p_parent, FeatureBody* p_body)
	{
		if (p_body == nullptr) {
			return;
		}
		const std::vector<Feature*>& features = p_body->getFeatures();
		tinyxml2::XMLElement* body = p_parent.GetDocument()->NewElement(kBody);
		body->SetAttribute("name", p_body->GetName().c_str());
		// The node the features hang under comes before them: their own pose is
		// relative to it, so it has to be in the file for a moved body to keep the
		// place it was put in.
		if (Core::SceneSystem::Scene* scene = p_body->GetScene()) {
			writePose(*body, *scene, p_body->GetEntity());
		}
		for (Feature* feature : features) {
			if (feature != nullptr) {
				writeFeature(*body, *feature, features);
			}
		}
		p_parent.InsertEndChild(body);
	}

	void MoonDocument::close()
	{
		// The bodies are taken out of the list in one piece, and the sketches leave the
		// sketch manager before the bodies go: a stale pointer there is a crash the next
		// time a drawing tool asks about it. This is the order open() takes the bodies
		// that were up before apart in - closing a document leaves the same scene behind
		// as starting the application does.
		std::vector<std::unique_ptr<FeatureBody>> bodies = FeatureBody::TakeAll();
		for (const std::unique_ptr<FeatureBody>& body : bodies) {
			if (body == nullptr) {
				continue;
			}
			for (Feature* feature : body->getFeatures()) {
				if (FeatureOps::IsType(*feature, "SketcherFeature")) {
					SketcherObjManager::instance().removeSketcherFeature(feature);
				}
			}
		}
		for (const std::unique_ptr<FeatureBody>& body : bodies) {
			if (body != nullptr) {
				body->clear();
			}
		}
		// The bodies are destroyed as the list goes out of scope here, which takes the
		// nodes they were shown as with them.
	}

	bool MoonDocument::copyBody(FeatureBody* p_body, std::string& p_out)
	{
		if (p_body == nullptr) {
			return false;
		}
		tinyxml2::XMLDocument doc;
		tinyxml2::XMLElement* root = doc.NewElement(kRoot);
		root->SetAttribute("version", kVersion);
		writeBody(*root, p_body);
		doc.InsertEndChild(root);
		tinyxml2::XMLPrinter printer;
		doc.Print(&printer);
		p_out = printer.CStr();
		return !p_out.empty();
	}

	FeatureBody* MoonDocument::pasteBody(const std::string& p_text)
	{
		if (p_text.empty()) {
			return nullptr;
		}
		tinyxml2::XMLDocument doc;
		if (doc.Parse(p_text.c_str(), p_text.size()) != tinyxml2::XML_SUCCESS) {
			CORE_ERROR("[MoonDocument] a copied body could not be read back");
			return nullptr;
		}
		const tinyxml2::XMLElement* root = doc.FirstChildElement(kRoot);
		const tinyxml2::XMLElement* bodyNode = root != nullptr
			? root->FirstChildElement(kBody)
			: nullptr;
		if (bodyNode == nullptr) {
			CORE_ERROR("[MoonDocument] a copied body carries no <Body> node");
			return nullptr;
		}

		// The copy is a body of its own: named after the one it came from (made unique) and
		// the active one from here on, so the next feature the user makes lands in it.
		FeatureBody* previousActive = FeatureBody::Active();
		FeatureBody* newBody = FeatureBody::Create(
			FeatureBody::UniqueName(getText(*bodyNode, "name", "Body")));
		if (newBody == nullptr) {
			return nullptr;
		}
		// The copy is put where the body it came from sits, before its features are
		// built: they hang under this node, so the node has to have its place first.
		if (Core::SceneSystem::Scene* scene = newBody->GetScene()) {
			readPose(*bodyNode, *scene, newBody->GetEntity());
		}
		if (!readBody(*bodyNode)) {
			// Nothing of the copy survives when it cannot be built: the features it made go
			// away with it and the body is taken out of the scene again.
			newBody->clear();
			std::vector<std::unique_ptr<FeatureBody>> bodies = FeatureBody::TakeAll();
			const auto isTheCopy = [newBody](const std::unique_ptr<FeatureBody>& p_body) {
				return p_body.get() == newBody;
				};
			bodies.erase(
				std::remove_if(bodies.begin(), bodies.end(), isTheCopy),
				bodies.end());
			FeatureBody::Adopt(std::move(bodies));
			FeatureBody::SetActive(previousActive);
			return nullptr;
		}
		CORE_INFO(
			"[MoonDocument] '{0}' was pasted as '{1}' ({2} feature(s))",
			getText(*bodyNode, "name", "Body"),
			newBody->GetName(),
			newBody->getFeatures().size());
		return newBody;
	}

	bool MoonDocument::save(const std::string& p_path)
	{
		tinyxml2::XMLDocument doc;
		tinyxml2::XMLElement* root = doc.NewElement(kRoot);
		root->SetAttribute("version", kVersion);
		// One node per body of the scene: the features of a body are a chain of their
		// own, so their links are indices into that body's list and the file has to keep
		// them apart. A scene with a single body writes exactly what it always did.
		int writtenFeatures = 0;
		for (FeatureBody* featureBody : FeatureBody::All()) {
			if (featureBody == nullptr) {
				continue;
			}
			const std::vector<Feature*>& features = featureBody->getFeatures();
			writeBody(*root, featureBody);
			writtenFeatures += static_cast<int>(features.size());
		}
		doc.InsertEndChild(root);
		FILE* stream = openStream(p_path, /*p_write=*/true);
		if (stream == nullptr) {
			CORE_ERROR("[MoonDocument] {0} could not be opened for writing", p_path);
			return false;
		}
		const tinyxml2::XMLError error = doc.SaveFile(stream);
		std::fclose(stream);
		if (error != tinyxml2::XML_SUCCESS) {
			CORE_ERROR(
				"[MoonDocument] {0} could not be written (tinyxml2 error {1})",
				p_path,
				static_cast<int>(error));
			return false;
		}
		CORE_INFO("[MoonDocument] wrote {0} feature(s) to {1}", writtenFeatures, p_path);
		return true;
	}

	bool MoonDocument::open(const std::string& p_path)
	{
		tinyxml2::XMLDocument doc;
		{
			FILE* stream = openStream(p_path, /*p_write=*/false);
			if (stream == nullptr) {
				CORE_ERROR("[MoonDocument] {0} could not be opened", p_path);
				return false;
			}
			const tinyxml2::XMLError error = doc.LoadFile(stream);
			std::fclose(stream);
			if (error != tinyxml2::XML_SUCCESS) {
				CORE_ERROR("[MoonDocument] {0} could not be read", p_path);
				return false;
			}
		}
		const tinyxml2::XMLElement* root = doc.FirstChildElement(kRoot);
		if (root == nullptr) {
			CORE_ERROR("[MoonDocument] {0} is not a Moon document", p_path);
			return false;
		}
		const int version = getInt(*root, "version", 0);
		if (version > kVersion) {
			CORE_ERROR(
				"[MoonDocument] {0} was written by a newer version ({1} > {2})",
				p_path,
				version,
				kVersion);
			return false;
		}
		const tinyxml2::XMLElement* body = root->FirstChildElement(kBody);
		if (body == nullptr) {
			CORE_ERROR("[MoonDocument] {0} has no body", p_path);
			return false;
		}

		// The bodies that are up now are put aside in one piece, and they stay alive: a
		// feature lists itself in the body it joins as soon as it is constructed, so what
		// is built here would otherwise be mixed with what is already there - and a file
		// that cannot be built has to leave the loaded scene untouched, which only works
		// while the bodies that are there are still in one piece.
		std::vector<std::unique_ptr<FeatureBody>> previousBodies = FeatureBody::TakeAll();
		std::vector<Feature*> previousFeatures;
		for (const std::unique_ptr<FeatureBody>& oldBody : previousBodies) {
			const std::vector<Feature*>& chain = oldBody->getFeatures();
			previousFeatures.insert(previousFeatures.end(), chain.begin(), chain.end());
		}
		// What this read has made so far, so a failure half way can take it all back out
		// again and leave the bodies that were there before in place.
		std::vector<FeatureBody*> createdBodies;
		std::vector<Feature*> allFeatures;
		const auto rollback = [&previousBodies, &createdBodies]() {
			for (FeatureBody* body : createdBodies) {
				if (body != nullptr) {
					body->clear();
				}
			}
			FeatureBody::TakeAll();  // the bodies that were just made
			FeatureBody::Adopt(std::move(previousBodies));
			};

		// Every body of the document, in the order it was written.
		for (const tinyxml2::XMLElement* bodyNode = root->FirstChildElement(kBody);
			bodyNode != nullptr;
			bodyNode = bodyNode->NextSiblingElement(kBody)) {
			FeatureBody* newBody = FeatureBody::Create(getText(*bodyNode, "name", "Body"));
			createdBodies.push_back(newBody);

			// Where this body sat when it was saved, put back before its features are
			// built: they hang under the body's node, so its placement is what they
			// are relative to and what has to be in place for them to come back where
			// they were.
			if (Core::SceneSystem::Scene* scene
				= newBody != nullptr ? newBody->GetScene() : nullptr) {
				readPose(*bodyNode, *scene, newBody->GetEntity());
			}
			if (!readBody(*bodyNode)) {
				rollback();
				return false;
			}
			const std::vector<Feature*>& loaded = newBody->getFeatures();
			allFeatures.insert(allFeatures.end(), loaded.begin(), loaded.end());
		}

		// Everything the file asked for exists, so the bodies that were up before are
		// taken apart now: their features leave the scene with their actors, and their
		// sketches leave the sketch manager - a stale pointer there is a crash the next
		// time a drawing tool asks about it.
		for (Feature* feature : previousFeatures) {
			if (FeatureOps::IsType(*feature, "SketcherFeature")) {
				SketcherObjManager::instance().removeSketcherFeature(feature);
			}
		}
		for (const std::unique_ptr<FeatureBody>& oldBody : previousBodies) {
			oldBody->clear();
		}
		previousBodies.clear();

		// A feature the file described but that came out without a shape is worth saying
		// out loud: the model would otherwise just be missing a part of itself.
		for (Feature* feature : allFeatures) {
			if (FeatureOps::FeatureShape(*feature).isNull()) {
				CORE_WARN(
					"[MoonDocument] {0} came back without a shape",
					feature->GetName());
			}
		}
		CORE_INFO(
			"[MoonDocument] read {0} feature(s) in {1} body(ies) from {2}",
			allFeatures.size(),
			createdBodies.size(),
			p_path);
		return true;
	}
}
