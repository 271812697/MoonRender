#include <tinyxml2.h>
#include <tracy/Tracy.hpp>
#include <Core/Engine.h>
#include <Core/SceneSystem/SceneUtils.h>
#include <Ecs/Scene.h>
#include <map>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include "core/component/TopoShapeView.h"
#include "core/EcsContext.h"
#include "core/component/TopoShapeManager.h"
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

#include "renderer/SceneView.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include "core/JobSystem.h"
#include "Tools.h"
#include <TopoDS.hxx>
#include <BRep_Tool.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <TopExp_Explorer.hxx>

namespace
{
	Maths::FVector3 HsvToRgb(float p_hue, float p_saturation, float p_value)
	{
		const int i = static_cast<int>(p_hue * 6.0f);
		const float f = p_hue * 6.0f - i;
		const float p = p_value * (1.0f - p_saturation);
		const float q = p_value * (1.0f - f * p_saturation);
		const float t = p_value * (1.0f - (1.0f - f) * p_saturation);
		switch (i % 6)
		{
		case 0: return { p_value, t, p };
		case 1: return { q, p_value, p };
		case 2: return { p, p_value, t };
		case 3: return { p, q, p_value };
		case 4: return { t, p, p_value };
		default: return { p_value, p, q };
		}
	}

	// Light per-solid color: faces outside any solid get a neutral gray, and
	// each solid gets a pastel hue spaced by the golden angle so neighboring
	// solids stay visually distinct.
	Maths::FVector4 DomainColorForSolid(int p_solidIndex)
	{
		if (p_solidIndex < 0) {
			return Maths::FVector4{ 0.85f, 0.85f, 0.88f, 1.0f };
		}
        if (p_solidIndex==0) {
            return Maths::FVector4{ 1.0f, 1.0f, 1.0f, 1.0f };
        }
		const float hue = std::fmod(p_solidIndex * 137.508f, 360.0f) / 360.0f;
		const auto rgb = HsvToRgb(hue, 0.38f, 0.95f);
		return Maths::FVector4{ rgb.x, rgb.y, rgb.z, 1.0f };
	}
}

namespace Core::ECS::Components
{
	namespace
	{
		/// Creates a topology entity through the engine and enters it in the scene.
		::Ecs::Entity CreateTopoEntity(Core::Engine* p_engine, Ecs::Scene& p_scene,
			const std::string& p_name, const std::string& p_tag)
		{
			if (p_engine == nullptr)
			{
				return {};
			}
			::Ecs::Entity const entity = p_engine->CreateEntity(p_name, p_tag);
			p_scene.AddEntity(entity);
			return entity;
		}
	}

	TopoShapeView::TopoShapeView(::Ecs::Entity p_entity, Core::Engine* p_engine, Ecs::Scene* p_scene)
		: m_entity(p_entity), m_engine(p_engine), m_scene(p_scene)
	{
	}

	std::string TopoShapeView::GetName() const
	{
		return m_scene != nullptr ? Ecs::NameOf(*m_scene, m_entity) : std::string();
	}

	std::string TopoShapeView::GetTag() const
	{
		return m_scene != nullptr ? Ecs::TagOf(*m_scene, m_entity) : std::string();
	}

	::Ecs::Entity TopoShapeView::ChildOf(const char* p_name) const
	{
		return m_scene != nullptr
			? ::Ecs::ChildEntityByName(*m_scene, m_entity, p_name)
			: ::Ecs::Entity{};
	}

	TopoShapeView::~TopoShapeView()
	{
	}

	Part::TopoShapeViewData& TopoShapeView::D()
	{
		return m_data;
	}

	Part::TopoShapeViewData const& TopoShapeView::D() const
	{
		return m_data;
	}

	bool TopoShapeView::SyncShape()
	{
		// Every shape entity - parametric, direct/cleanup or preview - has the same source:
		// the CTopoShape row in TopoShapeManager. The row's revision is the only invalidation
		// signal the view watches.
		MOON::CTopoShape const* const component
			= ::MOON::EcsContext::Instance().GetTopoShapeManager().Find(m_entity);
		if (component == nullptr)
		{
			return false;
		}
		const std::uint64_t revision = component->GetRevision();
		if (revision != m_presentedRevision)
		{
			m_presentedRevision = revision;
			discretizationShape();
			return true;
		}
		return false;
	}

    HighLightOption& TopoShapeView::getHightLightOption()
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

	Maths::FVector4 TopoShapeView::GetColor() const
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

	void TopoShapeView::SetColor(const Maths::FVector4& p_color)
	{
		D().color = p_color;
		ApplyColor();
	}

	void TopoShapeView::ApplyColor()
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

    void TopoShapeView::switchHighLightMode(HighLightOption::Mode mode)
    {
        if (mode == HighLightOption::Mode::Color) {
            if (D().highOption.mode == HighLightOption::Mode::Transparent) {
                setChildsMeshTransParent({});
            }
        }
        D().highOption.mode = mode;
    }

    void TopoShapeView::SetDomainColors(const std::vector<Maths::FVector4>& p_colors)
    {
        // The table that was just built for the mesh: it is the baseline the candidates and
        // the hover write over, and the mesh itself already carries it, so nothing is queued.
        D().domainColors = p_colors;
        D().domainColorsDirty = false;
    }

    void TopoShapeView::SetDomainCandidates(const std::vector<int>& p_faceIndices)
    {
        D().domainCandidates = p_faceIndices;
        D().domainColorsDirty = true;
    }

    void TopoShapeView::SetDomainSelectColor(const Maths::FVector4& p_color)
    {
        D().domainCandidateColor = p_color;
        D().domainColorsDirty = true;
    }

    void TopoShapeView::SetDomainHoverColor(int p_faceIndex, const Maths::FVector4& p_color)
    {
        D().domainHoverIndex = p_faceIndex;
        D().domainHoverColor = p_color;
        D().domainColorsDirty = true;
    }

    void TopoShapeView::ClearDomainHoverColor()
    {
        D().domainHoverIndex = -1;
        D().domainColorsDirty = true;
    }

    void TopoShapeView::ApplyDomainColors()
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

    std::vector<Maths::FVector3> TopoShapeView::EdgeLineSegments(int p_edgeIndex) const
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

	void TopoShapeView::OnUpdate(float p_deltaTime)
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
        // An entity whose shape never came out - a thickness the kernel refused, say -
        // has no topology to build: no face domains, no edges, no vertices. Everything
        // below here creates actors, batches and BVHs for the shape, and doing that for
        // a shape that is not there is how an empty one used to take the process down.
        if (GetTopoShape().isNull()) {
            D().updateFace = false;
            D().updateEdge = false;
            D().updateVertex = false;
            D().updateChildMesh = false;
            return;
        }

        if (D().updateFace|| D().updateEdge) {
            ZoneScoped;
            auto& view = GetService(::Editor::Panels::SceneView);
            auto& renderer = view.GetRenderer();
            auto scene = view.GetScene();
            rebuildTopologyTree();
           
            if (D().updateFace) { 
                D().updateFace = false; 
                D().childMeshInfos.clear();
                std::vector<Data::ComplexGeoData::Domain> domains;
                {
                    ZoneScopedN("GetDomain");
                    Part::TopoShape const& topo = GetTopoShape();
                    topo.getDomainfaces(domains, topo.getAccuracy());
                }
               
                std::vector<::Rendering::Geometry::VertexBVH> faceVertices;
                std::vector<unsigned int>indices;
                std::vector<Maths::FVector4>domainColor;
                unsigned int vertexOffset = 0;
                unsigned int indexOffset = 0;
                ::Ecs::Entity const faceChild = ChildOf("AllFaces");
                int domainIndex = -1;
                D().domainIndexToFaceChildIndex.resize(domains.size(),-1);
                std::vector<int>DomainIndexToi(domains.size(), -1);
                std::vector<int>domainId;
                std::vector<std::pair<int,int>>domainVertexNum;
                std::vector<std::pair<int, int>>domainIndexNum; 
                int numDomains =0 ;
                ZoneScopedN("Batch");
                for (int i = 0; i < domains.size(); i++) {
                    if (domains[i].facets.size() > 0) {
                        domainIndex++;
                        D().domainIndexToFaceChildIndex[i] = domainIndex;
                        DomainIndexToi[domainIndex] = i;
						ZoneScopedN("CreateLeafEntity");
                        // A leaf is an entity: the shape gives it its own name and its picking id,
                        // and the group it hangs under is a parent row (stage C of
                        // docs/FeatureRebuild.md - no editor object takes part).
                        ::Ecs::Entity const faceEntity =
                            CreateTopoEntity(m_engine, *scene, "Face_" + std::to_string(i), "TopoFace");
                        const auto& ss = D().faceSolidShell[i];
                        ::Ecs::SetParent(*scene, faceEntity,
                            getOrCreateTopoGroup(ss.second, "Faces"));
                        D().faceActors.push_back(faceEntity);
                        // The sub-shape id is the entity index of the leaf plus one: the same 17-bit
                        // number the picking target carries (Ecs::GetEntityIndex), so no id has to be
                        // allocated outside the entity table.
                        domainId.push_back(static_cast<int>(::Ecs::GetEntityIndex(faceEntity)) + 1);
                        // ss.first is the 0-based solid ordinal (matches the
                        // Solid_k actors in the topology tree); -1 = free face.
                        domainColor.push_back(DomainColorForSolid(ss.first));
                        D().childMeshInfos.push_back(std::make_pair<int, int>(indexOffset, domains[i].facets.size() * 3));
                        domainVertexNum.push_back({vertexOffset, domains[i].points.size() });
                        domainIndexNum.push_back({indexOffset ,domains[i].facets.size() * 3 });
                        vertexOffset += domains[i].points.size();
                        indexOffset += domains[i].facets.size() * 3;
                        numDomains++;
                    }
                }
                faceVertices.resize(vertexOffset);
                indices.resize(indexOffset);

                auto lamda = [&](JobDispatchArgs arg) {
                    ZoneScopedN("merge job");
                    int domainIndex=arg.jobIndex;
                    Maths::FVector2 indexId = Maths::FVector2{ domainIndex * 1.0f,domainId[domainIndex] * 1.0f };

                    int iIndex= DomainIndexToi[domainIndex];
                    for (int k = 0; k < domains[iIndex].points.size(); k++) {
                        faceVertices[domainVertexNum[domainIndex].first + k] = {
                            Maths::FVector3{ static_cast<float>(domains[iIndex].points[k].x),static_cast<float>(domains[iIndex].points[k].y),static_cast<float>(domains[iIndex].points[k].z) },
                            Maths::FVector2{ static_cast<float>(domains[iIndex].uvs[k].x),static_cast<float>(domains[iIndex].uvs[k].y) },
                            Maths::FVector3{ static_cast<float>(domains[iIndex].normals[k].x),static_cast<float>(domains[iIndex].normals[k].y),static_cast<float>(domains[iIndex].normals[k].z)},
                            indexId 
                        };
                    }
                    for (int k = 0; k < domains[iIndex].facets.size(); k++) {
                        indices[domainIndexNum[domainIndex].first + 3 * k] = domains[iIndex].facets[k].I1 + domainVertexNum[domainIndex].first;
                        indices[domainIndexNum[domainIndex].first + 3 * k + 1] = domains[iIndex].facets[k].I2 + domainVertexNum[domainIndex].first;
                        indices[domainIndexNum[domainIndex].first + 3 * k + 2] = domains[iIndex].facets[k].I3 + domainVertexNum[domainIndex].first;;
                    }
                };
                {
                    ZoneScopedN("Wait Batch");
                    MOON::System::JobSystem::Context mergeCtx;
                    MOON::System::JobSystem::Dispatch(mergeCtx, numDomains, 10, lamda);
                    MOON::System::JobSystem::Wait(mergeCtx);
                }
                ::Rendering::Resources::Mesh* faceMesh = nullptr;
                {
                    ZoneScopedN("faceMesh");

                    faceMesh = new ::Rendering::Resources::Mesh(
                        faceVertices,
                        indices,
                        0,
                        ::Rendering::Settings::EPrimitiveMode::TRIANGLES);
                    //add this for transparent
                    faceMesh->AddSubRangeBuffer();
                    faceMesh->AddMaterial(1,1);
                }
                auto model = Ecs::ModelOf(*m_scene, faceChild);
                model->GetMaterialNames().emplace_back("Face");
                model->ClearMeshes();
                model->AddMesh(faceMesh);
                D().faceMesh = faceMesh;
                faceMesh->ComputeBoundingSphereAndBox();
                model->computeBoxAndShpere();

                //these two tex have leaks!!!!
                //domain colors Tex
                ::Rendering::Settings::TextureDesc desc;
                desc.isTextureBuffer = true;
                desc.internalFormat = ::Rendering::Settings::EInternalFormat::RGBA32F;
                desc.buffetLen = domainColor.size() * sizeof(Maths::FVector4);
                desc.mutableDesc = ::Rendering::Settings::MutableTextureDesc{
                    .data = domainColor.data()
                };
                ::Rendering::Data::Texture* domainColorTex = new ::Rendering::Data::Texture(::Rendering::Settings::ETextureType::TEXTURE_BUFFER);
                if (std::getenv("MOON_UNIFORMS") != nullptr)
                {
                    // What the face colours hold before they go to the GPU: identical hashes in two
                    // modes mean the difference is downstream, a different hash means the CAD build
                    // produced different colours (docs/RenderThreadPlan.md §8.65).
                    uint64_t hash = 1469598103934665603ull;
                    const auto* bytes = reinterpret_cast<const uint8_t*>(domainColor.data());
                    for (size_t b = 0; b < desc.buffetLen; ++b) { hash = (hash ^ bytes[b]) * 1099511628211ull; }
                    std::fprintf(stderr, "[domain] colors=%zu hash=%016llx first=%.3f,%.3f,%.3f,%.3f\n",
                        domainColor.size(), static_cast<unsigned long long>(hash),
                        domainColor.empty() ? 0.0f : domainColor[0].x,
                        domainColor.empty() ? 0.0f : domainColor[0].y,
                        domainColor.empty() ? 0.0f : domainColor[0].z,
                        domainColor.empty() ? 0.0f : domainColor[0].w);
                    std::fflush(stderr);
                }
                domainColorTex->Allocate(desc);
                // 创建并注册默认材质
                ::Rendering::Data::MaterialInstance* tempMat = Ecs::MaterialAtIndex(*m_scene, faceChild, 0);
                tempMat->SetProperty("domainColorTex", domainColorTex);
                // The colour table stays with the shape: it is what the hover and the
                // selection write over, and the material already draws it.
                SetDomainColors(domainColor);
                setChildsMeshTransParent({},false);
            }
            if (D().updateEdge)
            {
                ZoneScopedN("updateEdge");
                static MOON::System::JobSystem::Context ctx;
                D().updateEdge = false;
                std::vector<Maths::FVector3>linePoints;
                std::vector<Data::ComplexGeoData::Line>LineRanges;
                // Maps each valid edge index to its global edge index; it is
                // used to look up the edge's ancestor shell when grouping.
                std::vector<int>lineIndexToi;
                {
                    ZoneScopedN("getLines");
                    TopoDS_Shape shape = GetTopoShape().getShape();
                    if (!shape.IsNull()) {
                        // build up map edge->face
                        TopTools_IndexedDataMapOfShapeListOfShape edge2Face;
                        TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, edge2Face);
                        TopTools_IndexedMapOfShape edgeMap;
                        TopExp::MapShapes(shape, TopAbs_EDGE, edgeMap);
                        std::vector<std::vector<gp_Pnt>> pointArray(edgeMap.Extent(), std::vector<gp_Pnt>());
                        auto lamda = [&](JobDispatchArgs arg) {
                            int i = arg.jobIndex+1;
                            const TopoDS_Edge& aEdge = TopoDS::Edge(edgeMap(i));
                            std::vector<gp_Pnt> points;

                            if (!Part::Tools::getPolygon3D(aEdge, points)) {
                                // the edge has not its own triangulation, but then a face the edge is attached to
                                // must provide this triangulation

                                // Look for one face in our map (it doesn't care which one we take)
                                int index = edge2Face.FindIndex(aEdge);
                                if (index < 1) {
                                    return;
                                }
                                const auto& faces = edge2Face.FindFromIndex(index);
                                if (faces.IsEmpty()) {
                                    return;
                                }
                                const TopoDS_Face& aFace = TopoDS::Face(faces.First());
                                if (!Part::Tools::getPolygonOnTriangulation(aEdge, aFace, points)) {
                                    return;
                                }
                            }
                            pointArray[arg.jobIndex] = std::move(points);
                        };
                        MOON::System::JobSystem::Context ctx;
                        MOON::System::JobSystem::Dispatch(ctx, edgeMap.Extent(), 10, lamda);
                        MOON::System::JobSystem::Wait(ctx);

                        int validLineNums = 0;
                        int vertexOffset = 0;
                        int numVertex = 0;
                        for (int i = 0; i < pointArray.size(); i++) {
                            if (pointArray[i].size() > 0) {
                                lineIndexToi.push_back(i);
                                validLineNums++;
                                LineRanges.emplace_back();
                                LineRanges.back().I1 = vertexOffset;
                                LineRanges.back().I2 = vertexOffset+ pointArray[i].size() - 1;
                                numVertex += pointArray[i].size();
                                vertexOffset = LineRanges.back().I2 + 1;
                            }
                        }
                        linePoints.resize(numVertex);
                        auto mergeVertex = [&](JobDispatchArgs arg) {
                            int i = lineIndexToi[arg.jobIndex];
                            for (int k = LineRanges[arg.jobIndex].I1; k <= LineRanges[arg.jobIndex].I2; k++) {
                                gp_Pnt& p=pointArray[i][k - LineRanges[arg.jobIndex].I1];
                                linePoints[k] = {static_cast<float>(p.X()),static_cast<float>(p.Y()) ,static_cast<float>(p.Z()) };
                            }
                        };
                        MOON::System::JobSystem::Dispatch(ctx, validLineNums, 10, mergeVertex);
                        MOON::System::JobSystem::Wait(ctx);
                    }
                }
                D().edgeRawToChildIndex.clear();
                for (int visible = 0; visible < static_cast<int>(lineIndexToi.size()); ++visible) {
                    const int raw = lineIndexToi[visible];
                    if (raw < 0) {
                        continue;
                    }
                    if (raw >= static_cast<int>(D().edgeRawToChildIndex.size())) {
                        D().edgeRawToChildIndex.resize(raw + 1, -1);
                    }
                    D().edgeRawToChildIndex[raw] = visible;
                }
                //build lines
                std::vector<::Rendering::Geometry::VertexBVH> p_vertices;
                std::vector<uint32_t>lineIndex;
                ::Ecs::Entity const edgeChild = ChildOf("AllEdges");
                p_vertices.reserve(linePoints.size());
                D().edgeLeafActors.resize(LineRanges.size());
                D().edgeIndexRanges.clear();
                D().edgeIndexRanges.reserve(LineRanges.size());
                for (int i = 0; i < LineRanges.size(); i++) {
                    ZoneScopedN("line");
                    auto& l = LineRanges[i];
                    // The valid edge i corresponds to the global edge
                    // lineIndexToi[i]. An edge shared by several shells gets one
                    // leaf actor per shell so the TreeView shows the real
                    // topology; the first actor provides the picking ID that is
                    // stored in the line vertices.
                    std::vector<int> shells;
                    if (i < static_cast<int>(lineIndexToi.size()) &&
                        lineIndexToi[i] < static_cast<int>(D().edgeShells.size())) {
                        shells = D().edgeShells[lineIndexToi[i]];
                    }
                    if (shells.empty()) {
                        shells.push_back(-1);
                    }
                    const int edgeIndexStart = static_cast<int>(lineIndex.size());
                    float subLineId = 0.0f;
                    for (size_t s = 0; s < shells.size(); s++) {
                        // The leaf is an entity; the picking id comes from the scene, which keeps it
                        // small enough for the float the shader carries (stage C of
                        // docs/FeatureRebuild.md).
                        ::Ecs::Entity const edgeEntity =
                            CreateTopoEntity(m_engine, *scene, "Edge_" + std::to_string(i), "TopoEdge");
                        ::Ecs::SetParent(*scene, edgeEntity,
                            getOrCreateTopoGroup(shells[s], "Edges"));
                        D().edgeActors.push_back(edgeEntity);
                        D().edgeLeafActors[i].push_back(edgeEntity);
                        if (s == 0) {
                            subLineId = static_cast<float>(::Ecs::GetEntityIndex(edgeEntity) + 1);
                        }
                    }
                    for (int k = l.I1; k <= l.I2 - 1; k++) {
                        ::Rendering::Geometry::VertexBVH v;
                        v.position = linePoints[k];
                        v.domainId.x = i * 1.0f;
                        v.domainId.y = subLineId;
                        p_vertices.emplace_back(v);

                        lineIndex.push_back(k);
                        lineIndex.push_back(k + 1);
                    }
                    ::Rendering::Geometry::VertexBVH v;
                    v.position = linePoints[l.I2];
                    v.domainId.x = i * 1.0f;
                    v.domainId.y = subLineId;
                    p_vertices.emplace_back(v);

                    D().edgeIndexRanges.emplace_back(
                        edgeIndexStart, static_cast<int>(lineIndex.size()) - edgeIndexStart);
                }
               
                auto lineMesh = new ::Rendering::Resources::Mesh(
                    p_vertices,
                    lineIndex,
                    0,
                    ::Rendering::Settings::EPrimitiveMode::LINES);
                D().lineMesh = lineMesh;
                //lineMesh->ComputeBoundingSphereAndBox();
                auto lineModel = Ecs::ModelOf(*m_scene, edgeChild);
                lineModel->GetMaterialNames().emplace_back("Line");
                lineModel->ClearMeshes();
                lineModel->AddMesh(lineMesh);

                auto computeBox = [=](JobDispatchArgs arg) {
                    lineMesh->ComputeBoundingSphereAndBox();
                    lineModel->computeBoxAndShpere();
                    };
                MOON::System::JobSystem::Execute(ctx, computeBox);
                updateEdgeMesh();
            }
            // The topology actors (Solid/Shell/Face_*/Edge_*) were rebuilt;
            // ask the TreeView to refresh so the new hierarchy is visible.
            GetTreeViewSync.Refresh();
        }
        // The vertices are a batch of their own, on the "AllVertices" render child:
        // none of the topology tree is rebuilt for them, which is why they are not
        // part of the block above - that one drops and rebuilds the leaves.
        if (D().updateVertex)
        {
            ZoneScopedN("updateVertex");
            D().updateVertex = false;
            // One point per vertex of the shape, in the shape's own coordinates.
            // These are the topology vertices - the corners, and the points where a
            // curve closes or a cone comes to a tip - taken from the shape rather
            // than from the tessellation of the faces, so a dot sits exactly where a
            // reference would name the vertex.
            std::vector<::Rendering::Geometry::VertexBVH> p_vertices;
            std::vector<uint32_t> pointIndices;
            D().vertexPositions.clear();
            D().vertexLeafActors.clear();
            D().vertexIndexRanges.clear();
            D().vertexRawToChildIndex.clear();
            auto& scene = *GetService(::Editor::Panels::SceneView).GetScene();
            const TopoDS_Shape shape = GetTopoShape().getShape();
            if (!shape.IsNull()) {
                TopTools_IndexedMapOfShape vertexMap;
                TopExp::MapShapes(shape, TopAbs_VERTEX, vertexMap);
                D().vertexRawToChildIndex.assign(vertexMap.Extent(), -1);
                p_vertices.reserve(vertexMap.Extent());
                pointIndices.reserve(vertexMap.Extent());
                D().vertexPositions.reserve(vertexMap.Extent());
                D().vertexLeafActors.resize(vertexMap.Extent());
                D().vertexIndexRanges.reserve(vertexMap.Extent());
                for (int i = 1; i <= vertexMap.Extent(); ++i) {
                    const gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(vertexMap(i)));
                    const Maths::FVector3 position = {
                        static_cast<float>(p.X()),
                        static_cast<float>(p.Y()),
                        static_cast<float>(p.Z()) };
                    // A vertex sits under the shells of the edges that meet there. A
                    // vertex shared by two solids gets one leaf per shell, and the
                    // first one carries the id a pick reports - the way an edge does
                    // it (see the edge block above).
                    std::vector<int> shells;
                    if (i - 1 < static_cast<int>(D().vertexShells.size())) {
                        shells = D().vertexShells[i - 1];
                    }
                    if (shells.empty()) {
                        shells.push_back(-1);
                    }
                    float subVertexId = 0.0f;
                    for (size_t s = 0; s < shells.size(); ++s) {
                        // Entity leaf, scene-allocated picking id - the same rule as faces and edges.
                        ::Ecs::Entity const vertexEntity = CreateTopoEntity(
                            m_engine, scene, "Vertex_" + std::to_string(i - 1), "TopoVertex");
                        ::Ecs::SetParent(scene, vertexEntity,
                            getOrCreateTopoGroup(shells[s], "Vertices"));
                        D().vertexActors.push_back(vertexEntity);
                        D().vertexLeafActors[i - 1].push_back(vertexEntity);
                        if (s == 0) {
                            subVertexId = static_cast<float>(::Ecs::GetEntityIndex(vertexEntity) + 1);
                        }
                    }
                    ::Rendering::Geometry::VertexBVH v;
                    v.position = position;
                    // domainId.x is the vertex's own index, domainId.y the leaf actor
                    // a pick of this dot resolves to (that is the field the picking
                    // shader writes out, the same way the lines use it). texCoords.x
                    // carries the index for anything that reads the mesh instead.
                    v.texCoords = { static_cast<float>(i - 1), 0.0f };
                    v.domainId = { static_cast<float>(i - 1), subVertexId };
                    p_vertices.emplace_back(v);
                    const int pointIndex = static_cast<int>(pointIndices.size());
                    pointIndices.push_back(static_cast<uint32_t>(pointIndex));
                    D().vertexRawToChildIndex[i - 1] = static_cast<int>(D().vertexPositions.size());
                    D().vertexPositions.push_back(position);
                    D().vertexIndexRanges.emplace_back(pointIndex, 1);
                }
            }
            ::Ecs::Entity const vertexChild = ChildOf("AllVertices");
            if (!vertexChild.isNull() && m_scene != nullptr) {
                auto* vertexMesh = new ::Rendering::Resources::Mesh(
                    p_vertices,
                    pointIndices,
                    0,
                    ::Rendering::Settings::EPrimitiveMode::POINTS);
                D().vertexMesh = vertexMesh;
                auto* vertexModel = Ecs::ModelOf(*m_scene, vertexChild);
                vertexModel->GetMaterialNames().emplace_back("Point");
                vertexModel->ClearMeshes();
                vertexModel->AddMesh(vertexMesh);
                // The points are few, so the box is taken here like the faces do it
                // rather than on a job thread like the (often long) line mesh.
                vertexMesh->ComputeBoundingSphereAndBox();
                vertexModel->computeBoxAndShpere();
                updateVertexMesh();
            }
        }
        if (D().updateChildMesh) {
            D().updateChildMesh = false;
            updateChildMesh();
        }
	}

    void TopoShapeView::OnStart()
    {
        if (GetTag() == "Sketcher") {
            D().color = Maths::FVector4(0,1,1,0.5);
            ApplyColor();
        }
    }

    void TopoShapeView::updateChildBuffer()
    {
        D().updateChildMesh = true;
    }

    std::vector<std::pair<int, int>> TopoShapeView::GetChildMeshInfo()
    {
        return D().childMeshInfos;
        
    }

    void TopoShapeView::setChildsMeshTransParent(const std::vector<int>& childs, bool updateBuffer )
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

    void TopoShapeView::rebuildTopologyTree()
    {
        auto& scene = *GetService(::Editor::Panels::SceneView).GetScene();

        // Destroy the previous topology leaves and group entities. The batched
        // meshes on the "AllFaces"/"AllEdges"/"AllVertices" render children are not touched here.
        // Leaves go before their shell/solid parents, so a group never takes a leaf down with it
        // through the parent row (the order the actor version had to spell out).
        std::vector<::Ecs::Entity> toDestroy;
        const auto collectLeaves = [&scene, &toDestroy](const auto& p_entities) {
            for (const ::Ecs::Entity entity : p_entities) {
                if (!entity.isNull() && scene.HasEntity(entity)) {
                    toDestroy.push_back(entity);
                }
            }
        };
        collectLeaves(D().faceActors);
        collectLeaves(D().edgeActors);
        collectLeaves(D().vertexActors);
        std::vector<::Ecs::Entity> shells;
        std::vector<::Ecs::Entity> solids;
        std::vector<::Ecs::Entity> fallbacks;
        for (const ::Ecs::Entity entity : D().topoGroupList) {
            if (!entity.isNull() && scene.HasEntity(entity)) {
                const std::string& tag = scene.GetManagers().GetEntityInfoManager().GetTag(entity);
                if (tag == "Shell") {
                    shells.push_back(entity);
                }
                else if (tag == "Solid") {
                    solids.push_back(entity);
                }
                else {
                    fallbacks.push_back(entity);
                }
            }
        }
        toDestroy.insert(toDestroy.end(), shells.begin(), shells.end());
        toDestroy.insert(toDestroy.end(), solids.begin(), solids.end());
        toDestroy.insert(toDestroy.end(), fallbacks.begin(), fallbacks.end());
        // By entity: the tree destroy takes the rows and the id and tells the Moon side, so the
        // shape row of a leaf does not outlive it (stage C of docs/FeatureRebuild.md).
        if (m_engine != nullptr) {
            for (const ::Ecs::Entity entity : toDestroy) {
                Core::SceneSystem::DestroyEntityTree(*m_engine, scene, entity);
            }
        }
        D().faceActors.clear();
        D().edgeActors.clear();
        D().vertexActors.clear();
        D().topoGroupList.clear();
        D().shellGroups.clear();
        D().solidGroups.clear();
        D().fallbackGroups.clear();
        D().lineMesh = nullptr;
        D().vertexMesh = nullptr;
        D().faceMesh = nullptr;
        D().edgeIndexRanges.clear();
        D().edgeRawToChildIndex.clear();
        D().edgeLeafActors.clear();
        D().vertexIndexRanges.clear();
        D().vertexRawToChildIndex.clear();
        D().vertexLeafActors.clear();
        D().faceSolidShell.clear();
        D().shellSolid.clear();
        D().edgeShells.clear();
        D().vertexShells.clear();

        const TopoDS_Shape shape = GetTopoShape().getShape();
        if (shape.IsNull()) {
            return;
        }

        // Index all solids and shells in explorer order.
        TopTools_IndexedMapOfShape solidMap;
        TopTools_IndexedMapOfShape shellMap;
        for (TopExp_Explorer ex(shape, TopAbs_SOLID); ex.More(); ex.Next()) {
            solidMap.Add(ex.Current());
        }
        for (TopExp_Explorer ex(shape, TopAbs_SHELL); ex.More(); ex.Next()) {
            shellMap.Add(ex.Current());
        }

        // For every shell, remember which solid owns it (or -1 if free).
        TopTools_IndexedDataMapOfShapeListOfShape shell2Solid;
        TopExp::MapShapesAndAncestors(shape, TopAbs_SHELL, TopAbs_SOLID, shell2Solid);
        D().shellSolid.assign(shellMap.Extent(), -1);
        for (int i = 1; i <= shellMap.Extent(); ++i) {
            const TopoDS_Shape& shell = shellMap(i);
            if (shell2Solid.Contains(shell)) {
                const auto& solids = shell2Solid.FindFromKey(shell);
                if (!solids.IsEmpty()) {
                    D().shellSolid[i - 1] = solidMap.FindIndex(solids.First()) - 1;
                }
            }
        }

        // Map every face (global explorer order, same as the domains array)
        // to its ancestor solid/shell indices.
        TopTools_IndexedDataMapOfShapeListOfShape face2Solid;
        TopTools_IndexedDataMapOfShapeListOfShape face2Shell;
        TopExp::MapShapesAndAncestors(shape, TopAbs_FACE, TopAbs_SOLID, face2Solid);
        TopExp::MapShapesAndAncestors(shape, TopAbs_FACE, TopAbs_SHELL, face2Shell);
        for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
            const TopoDS_Shape& face = ex.Current();
            int solidIdx = -1;
            int shellIdx = -1;
            if (face2Solid.Contains(face)) {
                const auto& solids = face2Solid.FindFromKey(face);
                if (!solids.IsEmpty()) {
                    solidIdx = solidMap.FindIndex(solids.First()) - 1;
                }
            }
            if (face2Shell.Contains(face)) {
                const auto& shells = face2Shell.FindFromKey(face);
                if (!shells.IsEmpty()) {
                    shellIdx = shellMap.FindIndex(shells.First()) - 1;
                }
            }
            D().faceSolidShell.emplace_back(solidIdx, shellIdx);
        }

        // Map every edge to ALL its ancestor shells. Use TopExp::MapShapes so
        // the order and uniqueness match the edge discretization below; edges
        // shared by several shells (the same TopoDS_Edge used by both solids)
        // then get one leaf actor per owning shell.
        TopTools_IndexedMapOfShape edgeMap;
        TopExp::MapShapes(shape, TopAbs_EDGE, edgeMap);
        TopTools_IndexedDataMapOfShapeListOfShape edge2Shell;
        TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_SHELL, edge2Shell);
        for (int i = 1; i <= edgeMap.Extent(); ++i) {
            const TopoDS_Shape& edge = edgeMap(i);
            std::vector<int> shells;
            if (edge2Shell.Contains(edge)) {
                const auto& shellsOfEdge = edge2Shell.FindFromKey(edge);
                for (TopTools_ListIteratorOfListOfShape it(shellsOfEdge); it.More(); it.Next()) {
                    // MapShapesAndAncestors adds the ancestor shell once per
                    // adjacent face path, so the same shell can appear several
                    // times for one edge; deduplicate before storing.
                    const int shellIdx = shellMap.FindIndex(it.Value()) - 1;
                    if (std::find(shells.begin(), shells.end(), shellIdx) == shells.end()) {
                        shells.push_back(shellIdx);
                    }
                }
            }
            D().edgeShells.push_back(std::move(shells));
        }

        // The same for the vertices, in the order the vertex mesh is built in (both
        // use TopExp::MapShapes, so index i is the same vertex): a vertex belongs to
        // the shells of the edges that meet there, which is what puts its dot under
        // the same Solid/Shell group as the edges and faces around it.
        TopTools_IndexedMapOfShape vertexMap;
        TopExp::MapShapes(shape, TopAbs_VERTEX, vertexMap);
        TopTools_IndexedDataMapOfShapeListOfShape vertex2Shell;
        TopExp::MapShapesAndAncestors(shape, TopAbs_VERTEX, TopAbs_SHELL, vertex2Shell);
        for (int i = 1; i <= vertexMap.Extent(); ++i) {
            const TopoDS_Shape& vertex = vertexMap(i);
            std::vector<int> shells;
            if (vertex2Shell.Contains(vertex)) {
                const auto& shellsOfVertex = vertex2Shell.FindFromKey(vertex);
                for (TopTools_ListIteratorOfListOfShape it(shellsOfVertex); it.More(); it.Next()) {
                    // One ancestor shell is listed per path through the shape, so
                    // deduplicate like the edges do.
                    const int shellIdx = shellMap.FindIndex(it.Value()) - 1;
                    if (std::find(shells.begin(), shells.end(), shellIdx) == shells.end()) {
                        shells.push_back(shellIdx);
                    }
                }
            }
            D().vertexShells.push_back(std::move(shells));
        }
    }

    ::Ecs::Entity TopoShapeView::getOrCreateTopoGroup(int shellIndex, const std::string& fallbackName)
    {
        Ecs::Scene* scene = m_scene;
        if (scene == nullptr) {
            return {};
        }

        // Only the registries of the current rebuild are consulted here. The
        // old groups are still alive (delay-destroyed at the end of the frame);
        // looking them up by name would re-attach the new topology to entities that
        // are about to be deleted, orphaning the new leaves.
        if (shellIndex < 0) {
            // Faces/edges without a shell ancestor: group them under a single
            // fallback group (e.g. "Faces" / "Edges").
            ::Ecs::Entity& groupEntity = D().fallbackGroups[fallbackName];
            if (groupEntity.isNull()) {
                groupEntity = CreateTopoEntity(m_engine, *scene, fallbackName, "TopoGroup");
                ::Ecs::SetParent(*scene, groupEntity, m_entity);
                D().topoGroupList.push_back(groupEntity);
            }
            return groupEntity;
        }

        auto it = D().shellGroups.find(shellIndex);
        ::Ecs::Entity shellEntity = it != D().shellGroups.end() ? it->second : ::Ecs::Entity{};
        if (shellEntity.isNull()) {
            ::Ecs::Entity parentEntity = m_entity;
            const int solidIdx = (shellIndex >= 0 && shellIndex < static_cast<int>(D().shellSolid.size()))
                ? D().shellSolid[shellIndex] : -1;
            if (solidIdx >= 0) {
                const std::string solidName = "Solid_" + std::to_string(solidIdx);
                ::Ecs::Entity solidEntity = D().solidGroups[solidIdx];
                if (solidEntity.isNull()) {
                    solidEntity = CreateTopoEntity(m_engine, *scene, solidName, "Solid");
                    ::Ecs::SetParent(*scene, solidEntity, m_entity);
                    D().topoGroupList.push_back(solidEntity);
                    D().solidGroups[solidIdx] = solidEntity;
                }
                parentEntity = solidEntity;
            }

            const std::string shellName = "Shell_" + std::to_string(shellIndex);
            shellEntity = CreateTopoEntity(m_engine, *scene, shellName, "Shell");
            ::Ecs::SetParent(*scene, shellEntity, parentEntity);
            D().topoGroupList.push_back(shellEntity);
            D().shellGroups[shellIndex] = shellEntity;
        }

        // The shell entity is always freshly created during this rebuild, so
        // its sub-groups are fresh as well. Faces and edges are separated into
        // their own empty parent entities ("Faces" / "Edges") per shell.
        ::Ecs::Entity group = ::Ecs::ChildEntityByName(*scene, shellEntity, fallbackName.c_str());
        if (group.isNull()) {
            group = CreateTopoEntity(m_engine, *scene, fallbackName, "TopoGroup");
            ::Ecs::SetParent(*scene, group, shellEntity);
            D().topoGroupList.push_back(group);
        }
        return group;
    }

	Part::TopoShape const& TopoShapeView::GetTopoShape() const
	{
		MOON::CTopoShape const* const component
			= ::MOON::EcsContext::Instance().GetTopoShapeManager().Find(m_entity);
		if (component != nullptr)
		{
			return component->GetTopoShape();
		}
		static const Part::TopoShape empty;
		return empty;
	}

    Part::TopoShape TopoShapeView::GetTopoFace(int childFaceId)
    {
        return GetTopoShape().getSubTopoShape(TopAbs_FACE, childFaceId + 1);
    }

    Part::TopoShape TopoShapeView::GetTopoEdge(int childFaceId)
    {
        return GetTopoShape().getSubTopoShape(TopAbs_EDGE, childFaceId + 1);
    }

    Part::TopoShape TopoShapeView::GetTopoEdgeByChildIndex(int p_childIndex)
    {
        for (int raw = 0; raw < static_cast<int>(D().edgeRawToChildIndex.size()); ++raw) {
            if (D().edgeRawToChildIndex[raw] == p_childIndex) {
                return GetTopoShape().getSubTopoShape(TopAbs_EDGE, raw + 1);
            }
        }
        return {};
    }

    Part::TopoShape TopoShapeView::GetTopoVertex(int childVertexId)
    {
        // Same enumeration the vertex batch is built with (TopExp::MapShapes), so
        // the index of a "Vertex_<i>" leaf is the index used here.
        return GetTopoShape().getSubTopoShape(TopAbs_VERTEX, childVertexId + 1);
    }

    void TopoShapeView::hoverChild(int childId)
    {
        
        if (D().highOption.mode == HighLightOption::Mode::Color) {
            SetDomainHoverColor(D().domainIndexToFaceChildIndex[childId], D().highOption.hoverColor);
        }
        else if(D().highOption.mode == HighLightOption::Mode::Transparent)
        {
            setChildsMeshTransParent({ D().domainIndexToFaceChildIndex[childId] });
        }
    }

    void TopoShapeView::selectChildFaces(const std::vector<int>& childIds)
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

    void TopoShapeView::hoverChildLine(int childId)
    {
        D().hoverLine = true;
        auto vertexArray = EdgeLineSegments(childId);
        D().hoverLineSeg.clear();
        D().hoverLineSeg.reserve(vertexArray.size());
        for (auto v : vertexArray) {
            D().hoverLineSeg.push_back(Eigen::Vector3f(v.x, v.y, v.z));;
        }
    }

    void TopoShapeView::selectChildLines(const std::vector<int>& childIds)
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

    void TopoShapeView::clearHover()
    {
        if (D().highOption.mode == HighLightOption::Mode::Color) {
            ClearDomainHoverColor();
        }
        else if (D().highOption.mode == HighLightOption::Mode::Transparent)
        {
            setChildsMeshTransParent({  });
        }
    }

    void TopoShapeView::clearHoverLine()
    {
        D().hoverLine = false;
    }

    void TopoShapeView::clearSelectLines()
    {
        D().selectLineSeg.clear();
    }

    void TopoShapeView::hoverChildVertex(int childId)
    {
        D().hoverVertex = true;
        D().hoverVertexId = childId;
    }

    void TopoShapeView::selectChildVertex(const std::vector<int>& childIds)
    {
        D().selectedVertexIds = childIds;
    }

    bool TopoShapeView::GetSubShapeMesh(
        TopAbs_ShapeEnum p_type,
        int p_subShapeIndex,
        SubShapeMesh& p_out) const
    {
        p_out.vertices.clear();
        p_out.indices.clear();
        if (p_subShapeIndex < 1) {
            return false;
        }
        const int rawIndex = p_subShapeIndex - 1;

        const auto extractRange = [&p_out](
            ::Rendering::Resources::Mesh* p_mesh,
            int p_offset,
            int p_count) -> bool
        {
            if (p_mesh == nullptr || p_offset < 0 || p_count <= 0) {
                return false;
            }
            const auto& indices = p_mesh->GetIndices();
            const auto& vertices = p_mesh->GetVerticesBVH();
            const int end = p_offset + p_count;
            if (end > static_cast<int>(indices.size())) {
                return false;
            }
            std::unordered_map<std::uint32_t, std::uint32_t> remap;
            p_out.vertices.reserve(static_cast<std::size_t>(p_count));
            p_out.indices.reserve(static_cast<std::size_t>(p_count));
            for (int i = p_offset; i < end; ++i) {
                const std::uint32_t global = indices[i];
                if (global >= vertices.size()) {
                    continue;
                }
                const auto inserted = remap.emplace(
                    global, static_cast<std::uint32_t>(p_out.vertices.size()));
                if (inserted.second) {
                    const Maths::FVector3& p = vertices[global].position;
                    p_out.vertices.emplace_back(p.x, p.y, p.z);
                }
                p_out.indices.push_back(inserted.first->second);
            }
            return !p_out.indices.empty();
        };

        if (p_type == TopAbs_FACE) {
            if (rawIndex >= static_cast<int>(D().domainIndexToFaceChildIndex.size())) {
                return false;
            }
            const int childId = D().domainIndexToFaceChildIndex[rawIndex];
            if (childId < 0 || childId >= static_cast<int>(D().childMeshInfos.size())) {
                return false;
            }
            const auto& range = D().childMeshInfos[childId];
            return extractRange(D().faceMesh, range.first, range.second);
        }
        if (p_type == TopAbs_EDGE) {
            if (rawIndex >= static_cast<int>(D().edgeRawToChildIndex.size())) {
                return false;
            }
            const int childId = D().edgeRawToChildIndex[rawIndex];
            if (childId < 0 || childId >= static_cast<int>(D().edgeIndexRanges.size())) {
                return false;
            }
            const auto& range = D().edgeIndexRanges[childId];
            return extractRange(D().lineMesh, range.first, range.second);
        }
        if (p_type == TopAbs_VERTEX) {
            if (rawIndex >= static_cast<int>(D().vertexRawToChildIndex.size())) {
                return false;
            }
            const int childId = D().vertexRawToChildIndex[rawIndex];
            if (childId < 0 || childId >= static_cast<int>(D().vertexIndexRanges.size())) {
                return false;
            }
            const auto& range = D().vertexIndexRanges[childId];
            return extractRange(D().vertexMesh, range.first, range.second);
        }
        return false;
    }

    bool TopoShapeView::GetSubShapeMesh(
        const TopoDS_Shape& p_subShape,
        SubShapeMesh& p_out) const
    {
        p_out.vertices.clear();
        p_out.indices.clear();
        const TopoDS_Shape& shape = GetTopoShape().getShape();
        if (shape.IsNull() || p_subShape.IsNull()) {
            return false;
        }
        const TopAbs_ShapeEnum type = p_subShape.ShapeType();
        if (type != TopAbs_FACE && type != TopAbs_EDGE && type != TopAbs_VERTEX) {
            return false;
        }
        TopTools_IndexedMapOfShape map;
        TopExp::MapShapes(shape, type, map);
        const int index = map.FindIndex(p_subShape);
        if (index <= 0) {
            return false;
        }
        return GetSubShapeMesh(type, index, p_out);
    }

    void TopoShapeView::clearHoverVertex()
    {
        D().hoverVertex = false;
        D().hoverVertexId = -1;
    }

    void TopoShapeView::clearSelectVertex()
    {
        D().selectedVertexIds.clear();
    }

    void TopoShapeView::discretizationFaceShape()
    {
        D().updateFace = true;
    }

    void TopoShapeView::discretizationEdgeShape()
    {
		D().updateEdge = true;
    }

    void TopoShapeView::discretizationVertexShape()
    {
        D().updateVertex = true;
    }

	void TopoShapeView::discretizationShape()
	{
        discretizationFaceShape();
        discretizationEdgeShape();
        discretizationVertexShape();
	}

    void TopoShapeView::updateChildMesh()
    {
        if (m_scene == nullptr) {
            // Detached: there is no row and no mesh to re-upload (the shape is discretized before
            // it is in a scene, and asking the scene then would dereference nothing).
            return;
        }
		D().curOpaqueChildMesh.clear();
		D().curTransparentChildMesh.clear();
        for (int i = 0;i < D().curOpaqueChildMeshIndex.size();i++) {
			int id = D().curOpaqueChildMeshIndex[i];
            if (id < static_cast<int>(D().faceActors.size())
                && m_scene != nullptr
                && m_scene->GetManagers().GetEntityInfoManager().IsActive(D().faceActors[id])) {
				D().curOpaqueChildMesh.push_back(D().childMeshInfos[id]);
            }   
        }
        for (int i = 0; i < D().curTransparentChildMeshIndex.size(); i++) {
			int id = D().curTransparentChildMeshIndex[i];
            if (id < static_cast<int>(D().faceActors.size())
                && m_scene != nullptr
                && m_scene->GetManagers().GetEntityInfoManager().IsActive(D().faceActors[id])) {
				D().curTransparentChildMesh.push_back(D().childMeshInfos[id]);
            }
        }
        if (m_scene == nullptr) {
            return;
        }
        auto model = Ecs::ModelOf(*m_scene, ChildOf("AllFaces"));
        auto mesh = model->GetMesh(0);
        mesh->UploadIndices(D().curOpaqueChildMesh, 0);
        mesh->UploadIndices(D().curTransparentChildMesh, 1);
        updateEdgeMesh();
        updateVertexMesh();
    }

    void TopoShapeView::updateEdgeMesh()
    {
        if (!D().lineMesh) {
            return;
        }
        const size_t edgeCount = D().edgeIndexRanges.size();
        if (edgeCount != D().edgeLeafActors.size()) {
            return;
        }

        // An edge is visible when at least one of its leaf actors is active;
        // IsActive already walks up the ancestors, so unchecking an "Edges"
        // group, a Shell or a Solid hides every edge below it.
        const auto& allIndices = D().lineMesh->GetIndices();
        std::vector<uint32_t> visibleIndices;
        for (size_t i = 0; i < edgeCount; ++i) {
            bool visible = false;
            for (const ::Ecs::Entity leaf : D().edgeLeafActors[i]) {
                if (m_scene == nullptr || m_scene->GetManagers().GetEntityInfoManager().IsActive(leaf)) {
                    visible = true;
                    break;
                }
            }
            if (!visible) {
                continue;
            }
            const auto& range = D().edgeIndexRanges[i];
            for (int k = 0; k < range.second; ++k) {
                visibleIndices.push_back(allIndices[range.first + k]);
            }
        }
        D().lineMesh->UploadIndices(visibleIndices, 0);
    }

    void TopoShapeView::updateVertexMesh()
    {
        if (!D().vertexMesh) {
            return;
        }
        const size_t vertexCount = D().vertexIndexRanges.size();
        if (vertexCount != D().vertexLeafActors.size()) {
            return;
        }

        // A vertex is drawn while at least one of its leaf actors is active;
        // IsActive walks up the ancestors, so unchecking a "Vertices" group, a
        // Shell or a Solid hides the dots below it - the way it hides its edges.
        const auto& allIndices = D().vertexMesh->GetIndices();
        std::vector<uint32_t> visibleIndices;
        visibleIndices.reserve(allIndices.size());
        for (size_t i = 0; i < vertexCount; ++i) {
            bool visible = false;
            for (const ::Ecs::Entity leaf : D().vertexLeafActors[i]) {
                if (m_scene == nullptr || m_scene->GetManagers().GetEntityInfoManager().IsActive(leaf)) {
                    visible = true;
                    break;
                }
            }
            if (!visible) {
                continue;
            }
            const auto& range = D().vertexIndexRanges[i];
            for (int k = 0; k < range.second; ++k) {
                visibleIndices.push_back(allIndices[range.first + k]);
            }
        }
        D().vertexMesh->UploadIndices(visibleIndices, 0);
    }
}
