#include <tracy/Tracy.hpp>
#include <Ecs/Scene.h>
#include <map>
#include <algorithm>
#include <cmath>
#include "core/component/CTopoShape.h"
#include "core/FeatureEntity.h"
#include "core/EcsContext.h"
#include "core/geometry/GeometryService.h"
#include "feature/Feature.h"
#include "feature/FeatureManager.h"
#include <Ecs/RenderableOps.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/ResourceManagement/MaterialManager.h>
#include <Ecs/MaterialOps.h>
#include <Ecs/EntityInfoOps.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/TransformManager.h>
#include "TopoShape.h"
#include "Core/ResourceManagement/ModelManager.h"
#include "Interactive/Im3DRenderer.h"

namespace Core::ECS::Components
{
	CTopoShape::CTopoShape(::Ecs::Entity p_entity, Core::Engine* p_engine, Ecs::Scene* p_scene)
		: m_entity(p_entity), m_engine(p_engine), m_scene(p_scene)
	{
	}

	std::string CTopoShape::GetName() const
	{
		return m_scene != nullptr ? Ecs::NameOf(*m_scene, m_entity) : std::string();
	}

	std::string CTopoShape::GetTag() const
	{
		return m_scene != nullptr ? Ecs::TagOf(*m_scene, m_entity) : std::string();
	}

	::Ecs::Entity CTopoShape::ChildOf(const char* p_name) const
	{
		return m_scene != nullptr
			? ::Ecs::ChildEntityByName(*m_scene, m_entity, p_name)
			: ::Ecs::Entity{};
	}

	CTopoShape::~CTopoShape()
	{
	}

	Part::TopoShapeViewData& CTopoShape::D()
	{
		return m_data;
	}

	Part::TopoShapeViewData const& CTopoShape::D() const
	{
		return m_data;
	}

    HighLightOption& CTopoShape::getHightLightOption()
    {
        return D().highOption;
    }

	namespace
	{
		/** The material the faces of an entity's shape are drawn with: the one the "AllFaces"
		 * render anchor carries, or null while the entity has none. */
		::Rendering::Data::MaterialInstance* FaceMaterialOf(
			Ecs::Scene& p_scene, ::Ecs::Entity p_entity)
		{
			::Ecs::Entity const faces = ::Ecs::ChildEntityByName(p_scene, p_entity, "AllFaces");
			if (faces.isNull()) {
				return nullptr;
			}
			return Ecs::MaterialAtIndex(p_scene, faces, 0);
		}
	}

	Maths::FVector4 CTopoShape::GetColor() const
	{
		// What is drawn is the material, and the material panel edits that material
		// directly, so the colour is read back from it when there is one: what a panel
		// shows and what the shape carries stay one and the same value.
		if (::Rendering::Data::MaterialInstance* material
			= (m_scene != nullptr ? FaceMaterialOf(*m_scene, m_entity) : nullptr)) {
			if (auto property = material->GetProperty("u_Albedo"); property.has_value()) {
				if (std::holds_alternative<Maths::FVector4>(property.value().value)) {
					return std::get<Maths::FVector4>(property.value().value);
				}
			}
		}
		return D().color;
	}

	void CTopoShape::SetColor(const Maths::FVector4& p_color)
	{
		D().color = p_color;
		ApplyColor();
	}

	void CTopoShape::ApplyColor()
	{
		::Rendering::Data::MaterialInstance* material
			= m_scene != nullptr ? FaceMaterialOf(*m_scene, m_entity) : nullptr;
		if (material == nullptr) {
			return;
		}
		material->SetProperty("u_Albedo", D().color);
        if (fabs(D().color.w - 1.0) > FLT_EPSILON) {
            material->SetBlendMode(::Rendering::Settings::EBlendMode::BLEND_TRANSPARENT);
            // The draw pass is chosen by IsTransparent(), not by the alpha in u_Albedo, and the
            // blend has to be allowed on the instance as well: with only the alpha set, a sketch
            // was drawn in the opaque pass and came out solid (see SceneRenderer's sort).
            material->SetTransparent(true);
            material->SetBlendable(true);
        }
	}

    void CTopoShape::switchHighLightMode(HighLightOption::Mode mode)
    {
        if (mode == HighLightOption::Mode::Color) {
            if (D().highOption.mode == HighLightOption::Mode::Transparent) {
                setChildsMeshTransParent({});
            }
        }
        D().highOption.mode = mode;
    }

    void CTopoShape::SetDomainColors(const std::vector<Maths::FVector4>& p_colors)
    {
        // The table that was just built for the mesh: it is the baseline the candidates and
        // the hover write over, and the mesh itself already carries it, so nothing is queued.
        D().domainColors = p_colors;
        D().domainColorsDirty = false;
    }

    void CTopoShape::SetDomainCandidates(const std::vector<int>& p_faceIndices)
    {
        D().domainCandidates = p_faceIndices;
        D().domainColorsDirty = true;
    }

    void CTopoShape::SetDomainSelectColor(const Maths::FVector4& p_color)
    {
        D().domainCandidateColor = p_color;
        D().domainColorsDirty = true;
    }

    void CTopoShape::SetDomainHoverColor(int p_faceIndex, const Maths::FVector4& p_color)
    {
        D().domainHoverIndex = p_faceIndex;
        D().domainHoverColor = p_color;
        D().domainColorsDirty = true;
    }

    void CTopoShape::ClearDomainHoverColor()
    {
        D().domainHoverIndex = -1;
        D().domainColorsDirty = true;
    }

    void CTopoShape::ApplyDomainColors()
    {
        if (D().domainColors.empty() || m_scene == nullptr) {
            return;
        }
        ::Ecs::Entity const faces = ChildOf("AllFaces");
        if (faces.isNull()) {
            return;
        }
        ::Rendering::Data::MaterialInstance* material = Ecs::MaterialAtIndex(*m_scene, faces, 0);
        if (material == nullptr) {
            return;
        }
        // The slot may hold a material that has no domain colour table at all (the user can
        // assign any .mat to the faces), so the property is allowed to be missing.
        const std::optional<::Rendering::Data::MaterialProperty> property =
            material->GetProperty("domainColorTex");
        const auto* texture = property ? std::get_if<::Rendering::Data::Texture*>(&property.value().value) : nullptr;
        if (texture == nullptr || *texture == nullptr) {
            return;
        }

        std::vector<Maths::FVector4> colors = D().domainColors;
        for (const int index : D().domainCandidates) {
            if (index >= 0 && index < static_cast<int>(colors.size())) {
                colors[index] = D().domainCandidateColor;
            }
        }
        if (D().domainHoverIndex >= 0
            && D().domainHoverIndex < static_cast<int>(colors.size())) {
            colors[D().domainHoverIndex] = D().domainHoverColor;
        }

        ::Rendering::Settings::TextureDesc desc;
        desc.isTextureBuffer = true;
        desc.internalFormat = ::Rendering::Settings::EInternalFormat::RGBA32F;
        desc.buffetLen = colors.size() * sizeof(Maths::FVector4);
        desc.mutableDesc = ::Rendering::Settings::MutableTextureDesc{
            .data = colors.data()
        };
        static_cast<::Rendering::Data::Texture*>(*texture)->Allocate(desc);
    }

    std::vector<Maths::FVector3> CTopoShape::EdgeLineSegments(int p_edgeIndex) const
    {
        std::vector<Maths::FVector3> segments;
        ::Rendering::Resources::Mesh* mesh = D().lineMesh;
        if (mesh == nullptr
            || p_edgeIndex < 0
            || p_edgeIndex >= static_cast<int>(D().edgeIndexRanges.size())) {
            return segments;
        }
        const auto& indices = mesh->GetIndices();
        const auto& vertices = mesh->GetVerticesBVH();
        const auto& range = D().edgeIndexRanges[p_edgeIndex];
        const int end = std::min(range.first + range.second, static_cast<int>(indices.size()));
        segments.reserve(static_cast<size_t>(std::max(0, end - range.first)));
        for (int i = range.first; i + 1 < end; i += 2) {
            segments.push_back(vertices[indices[i]].position);
            segments.push_back(vertices[indices[i + 1]].position);
        }
        return segments;
    }

	void CTopoShape::OnUpdate(float p_deltaTime)
	{
        // The face colours changed (a selection or the hover), so the table goes back to the
        // material. Done here rather than in the setters: allocating the texture is a GL call.
        if (D().domainColorsDirty) {
            D().domainColorsDirty = false;
            ApplyDomainColors();
        }
        auto& instance=MOON::ImRenderer::instance();
        // What the overlays below draw is stored in the shape's own space, the way
        // the batched meshes are: those are drawn with the entity's world matrix, so the
        // markers have to follow it too or a moved body would show them where the
        // shape was built.
        Maths::FMatrix4 world = Maths::FMatrix4::Identity;
        if (m_scene != nullptr) {
            ::Ecs::TransformManager& transforms = m_scene->GetManagers().GetTransformManager();
            ::Ecs::TransformManager::Instance const instance = transforms.GetInstance(m_entity);
            if (instance != 0) {
                world = transforms.GetWorldMatrix(instance);
            }
        }
        const auto toWorld = [&world](const Maths::FVector3& p) {
            const Maths::FVector3 w = Maths::FMatrix4::MulPoint(world, p);
            return Eigen::Vector3f(w.x, w.y, w.z);
            };
        if (D().hoverLine) {
            std::vector<Eigen::Vector3f> segments;
            segments.reserve(D().hoverLineSeg.size());
            for (const auto& p : D().hoverLineSeg) {
                segments.push_back(toWorld({ p.x(), p.y(), p.z() }));
            }
            instance.drawLineList(segments, 3.0f, Eigen::Vector4<uint8_t>(255, 0, 180, 255));
        }
        for (int i = 0;i < D().selectLineSeg.size();i++) {
            std::vector<Eigen::Vector3f> segments;
            segments.reserve(D().selectLineSeg[i].size());
            for (const auto& p : D().selectLineSeg[i]) {
                segments.push_back(toWorld({ p.x(), p.y(), p.z() }));
            }
            instance.drawLineList(segments, 3.0f, Eigen::Vector4<uint8_t>(255, 0, 130, 255));
        }
        // The vertex dot itself is drawn by its batch; this is the marker that says
        // which dot is hovered or picked - the same two colors the edges use.
        const auto drawVertexMarker =
            [&](int vertexId, const Eigen::Vector4<uint8_t>& color) {
                if (vertexId < 0
                    || vertexId >= static_cast<int>(D().vertexPositions.size())) {
                    return;
                }
                instance.drawPoint(
                    toWorld(D().vertexPositions[vertexId]), 14.0f, color);
            };
        if (D().hoverVertex) {
            drawVertexMarker(
                D().hoverVertexId, Eigen::Vector4<uint8_t>(255, 0, 180, 255));
        }
        for (int vertexId : D().selectedVertexIds) {
            drawVertexMarker(vertexId, Eigen::Vector4<uint8_t>(255, 0, 130, 255));
        }
	}

    void CTopoShape::OnStart()
    {
        if (GetTag() == "Sketcher") {
            D().color = Maths::FVector4(0,1,1,0.5);
            ApplyColor();
        }
    }

    void CTopoShape::updateChildBuffer()
    {
        MOON::FeatureEntity::RefreshVisibility(*this);
    }

    void CTopoShape::RefreshVisibility()
    {
        MOON::FeatureEntity::RefreshVisibility(*this);
    }

    std::vector<std::pair<int, int>> CTopoShape::GetChildMeshInfo()
    {
        return D().childMeshInfos;
        
    }

    void CTopoShape::setChildsMeshTransParent(const std::vector<int>& childs, bool updateBuffer )
    {
        if (updateBuffer) {
            updateChildBuffer();
        }

        std::vector<int>listTransparentIndex;
        std::vector<int>listOpaqueIndex;
        listTransparentIndex.resize(childs.size());
        listOpaqueIndex.resize(D().childMeshInfos.size() - childs.size());
        std::vector<int>table(D().childMeshInfos.size(),0);
        int indexTransparent = 0;
        int indexOpaque = 0;
        for (int i = 0; i < childs.size(); i++) {
            table[childs[i]] = 1;
        }
        for (int i = 0;i < table.size();i++) {
            if (table[i] == 1) {
                listTransparentIndex[indexTransparent++] = i;
            }
            else
            {
                listOpaqueIndex[indexOpaque++] = i;
            }
        }
		D().curTransparentChildMeshIndex = listTransparentIndex;
		D().curOpaqueChildMeshIndex = listOpaqueIndex;
    }

	Part::TopoShape& CTopoShape::GetTopoShape()
	{
		// The presentation's own copy is used by previews and other loose shapes; a feature
		// entity's shape lives in the backend Feature and is read through GetShapeCopy().
		return m_looseShape;
	}

	Part::TopoShape CTopoShape::GetShapeCopy()
	{
		const MOON::Geometry::FeatureHandle handle
			= ::MOON::EcsContext::Instance().GetFeatureManager().FindHandle(m_entity);
		if (handle) {
			MOON::GeometryService& geometry = MOON::GeometryService::Get();
			return geometry.TakeShape(geometry.GetFeatureShape(handle));
		}
		return m_looseShape;
	}

    Part::TopoShape CTopoShape::GetTopoFace(int childFaceId)
    {
        const Part::TopoShape shape = GetShapeCopy();
        if (MOON::GeometryService::Get().IsRunning()
            && !MOON::GeometryService::Get().IsGeometryThread())
        {
            return MOON::GeometryService::Get().TakeShape(
                MOON::GeometryService::Get().QuerySubShape(
                    shape.getShape(), static_cast<int32_t>(TopAbs_FACE),
                    childFaceId + 1));
        }
        return shape.getSubTopoShape(TopAbs_FACE, childFaceId + 1);
    }

    Part::TopoShape CTopoShape::GetTopoEdge(int childFaceId)
    {
        const Part::TopoShape shape = GetShapeCopy();
        if (MOON::GeometryService::Get().IsRunning()
            && !MOON::GeometryService::Get().IsGeometryThread())
        {
            return MOON::GeometryService::Get().TakeShape(
                MOON::GeometryService::Get().QuerySubShape(
                    shape.getShape(), static_cast<int32_t>(TopAbs_EDGE),
                    childFaceId + 1));
        }
        return shape.getSubTopoShape(TopAbs_EDGE, childFaceId + 1);
    }

    Part::TopoShape CTopoShape::GetTopoVertex(int childVertexId)
    {
        // Same enumeration the vertex batch is built with (TopExp::MapShapes), so
        // the index of a "Vertex_<i>" leaf is the index used here.
        const Part::TopoShape shape = GetShapeCopy();
        if (MOON::GeometryService::Get().IsRunning()
            && !MOON::GeometryService::Get().IsGeometryThread())
        {
            return MOON::GeometryService::Get().TakeShape(
                MOON::GeometryService::Get().QuerySubShape(
                    shape.getShape(), static_cast<int32_t>(TopAbs_VERTEX),
                    childVertexId + 1));
        }
        return shape.getSubTopoShape(TopAbs_VERTEX, childVertexId + 1);
    }

    void CTopoShape::hoverChild(int childId)
    {
        
        if (D().highOption.mode == HighLightOption::Mode::Color) {
            SetDomainHoverColor(D().domainIndexToFaceChildIndex[childId], D().highOption.hoverColor);
        }
        else if(D().highOption.mode == HighLightOption::Mode::Transparent)
        {
            setChildsMeshTransParent({ D().domainIndexToFaceChildIndex[childId] });
        }
    }

    void CTopoShape::selectChildFaces(const std::vector<int>& childIds)
    {
        if (D().highOption.mode == HighLightOption::Mode::Color) {
            std::vector<int>candidates;
            candidates.reserve(childIds.size());
            for (int i = 0;i < childIds.size();i++) {
                candidates.emplace_back(D().domainIndexToFaceChildIndex[childIds[i]]);
            }
            SetDomainCandidates(candidates);
            SetDomainSelectColor(D().highOption.selectColor);
        }
        else if (D().highOption.mode == HighLightOption::Mode::Transparent)
        {
            std::vector<int>candidates;
            candidates.reserve(childIds.size());
            for (int i = 0;i < childIds.size();i++) {
                candidates.emplace_back(D().domainIndexToFaceChildIndex[childIds[i]]);
            }
            setChildsMeshTransParent(candidates);
        }
    }

    void CTopoShape::hoverChildLine(int childId)
    {
        D().hoverLine = true;
        auto vertexArray = EdgeLineSegments(childId);
        D().hoverLineSeg.clear();
        D().hoverLineSeg.reserve(vertexArray.size());
        for (auto v : vertexArray) {
            D().hoverLineSeg.push_back(Eigen::Vector3f(v.x, v.y, v.z));;
        }
    }

    void CTopoShape::selectChildLines(const std::vector<int>& childIds)
    {
        D().selectLineSeg.clear();
        for (int i = 0;i < childIds.size();i++) {
            auto vertexArray = EdgeLineSegments(childIds[i]);
            D().selectLineSeg.emplace_back();
            auto& arr = D().selectLineSeg.back();
            arr.clear();
            arr.reserve(vertexArray.size());
            for (auto v : vertexArray) {
                arr.push_back(Eigen::Vector3f(v.x, v.y, v.z));;
            }
        }
    }

    void CTopoShape::clearHover()
    {
        if (D().highOption.mode == HighLightOption::Mode::Color) {
            ClearDomainHoverColor();
        }
        else if (D().highOption.mode == HighLightOption::Mode::Transparent)
        {
            setChildsMeshTransParent({  });
        }
    }

    void CTopoShape::clearHoverLine()
    {
        D().hoverLine = false;
    }

    void CTopoShape::clearSelectLines()
    {
        D().selectLineSeg.clear();
    }

    void CTopoShape::hoverChildVertex(int childId)
    {
        D().hoverVertex = true;
        D().hoverVertexId = childId;
    }

    void CTopoShape::selectChildVertex(const std::vector<int>& childIds)
    {
        D().selectedVertexIds = childIds;
    }

    void CTopoShape::clearHoverVertex()
    {
        D().hoverVertex = false;
        D().hoverVertexId = -1;
    }

    void CTopoShape::clearSelectVertex()
    {
        D().selectedVertexIds.clear();
    }

    void CTopoShape::discretizationFaceShape()
    {
        MOON::FeatureEntity::RequestDiscretization(m_entity);
    }

    void CTopoShape::discretizationEdgeShape()
    {
        MOON::FeatureEntity::RequestDiscretization(m_entity);
    }

    void CTopoShape::discretizationVertexShape()
    {
        MOON::FeatureEntity::RequestDiscretization(m_entity);
    }

	void CTopoShape::discretizationShape()
	{
        MOON::FeatureEntity::RequestDiscretization(m_entity);
	}

}
