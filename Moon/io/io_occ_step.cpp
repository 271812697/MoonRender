#include <tracy/Tracy.hpp>
#include "TopoShape.h"
#include "Ecs/Scene.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include <Ecs/RenderableOps.h>
#include "core/component/CTopoShape.h"
#include "core/FeatureEntity.h"
#include "core/FeatureComputeService.h"
#include "core/JobSystem.h"
#include "io_occ_step.h"
#include <Core/Engine.h>
#include <Core/ResourceManagement/ShaderManager.h>

#include "core/Global/ServiceLocator.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include <Ecs/MaterialOps.h>
#include <Ecs/EntityInfoOps.h>
#include <renderer/SceneView.h>
namespace MOON {
    // ?? STEP ????????
    namespace IO {
        struct LoadedDomain {

			std::vector<::Rendering::Geometry::VertexPositionNormal> vertex;
            std::vector<uint32_t> indices;
        };
		static bool LoadDomainsFromFile(const std::string& path, std::vector<LoadedDomain>& out)
		{
			std::ifstream in(path, std::ios::binary);
			if (!in.is_open()) return false;

			uint64_t domainCount = 0;
			in.read(reinterpret_cast<char*>(&domainCount), sizeof(domainCount));
			if (!in) return false;
			out.reserve((size_t)domainCount);

			for (uint64_t d = 0; d < domainCount; d++) {
				uint64_t ptSize = 0, nmlSize = 0, triSize = 0;
				in.read(reinterpret_cast<char*>(&ptSize), sizeof(ptSize));
				in.read(reinterpret_cast<char*>(&nmlSize), sizeof(nmlSize));
				in.read(reinterpret_cast<char*>(&triSize), sizeof(triSize));
				if (!in) return false;
				if (ptSize == 0) {
					std::cout << "[Mesh] domain " << d << " has no vertex, file may be corrupted: "
						<< path << std::endl;
					return false;
				}

				LoadedDomain dom;
				dom.vertex.resize((size_t)ptSize);
				dom.indices.resize((size_t)triSize * 3);

				// ?????? float3,????? read
				std::vector<double> raw((size_t)(ptSize + nmlSize) * 3);
				in.read(reinterpret_cast<char*>(raw.data()),
					(std::streamsize)(raw.size() * sizeof(double)));
				if (!in) return false;

				for (size_t i = 0; i < ptSize; i++) {
					dom.vertex[i].position = {
						(float)raw[i * 3 + 0], (float)raw[i * 3 + 1], (float)raw[i * 3 + 2]
					};
				}

				in.read(reinterpret_cast<char*>(dom.indices.data()),
					(std::streamsize)(dom.indices.size() * sizeof(uint32_t)));
				if (!in) return false;

				// ??????:????? GPU ????????,????????,
				// ?????????????(????,????????)?
				{
					std::vector<uint32_t> safeIndices;
					safeIndices.reserve(dom.indices.size());
					for (size_t t = 0; t + 2 < dom.indices.size(); t += 3) {
						const uint32_t i0 = dom.indices[t];
						const uint32_t i1 = dom.indices[t + 1];
						const uint32_t i2 = dom.indices[t + 2];
						if (i0 >= ptSize || i1 >= ptSize || i2 >= ptSize) {
							continue;
						}
						safeIndices.push_back(i0);
						safeIndices.push_back(i1);
						safeIndices.push_back(i2);
					}
					if (safeIndices.size() != dom.indices.size()) {
						std::cout << "[Mesh] domain " << d << ": dropped "
							<< (dom.indices.size() - safeIndices.size()) / 3
							<< " out-of-range triangle(s)" << std::endl;
						dom.indices.swap(safeIndices);
					}
				}

				// ??:?? nmlSize == ptSize ?????????????
				// ????(???????)???????????,???????
				// (0,0,0),? Standard.shader ? normalize(0) ??? NaN,???????
				if (nmlSize == ptSize) {
					for (size_t i = 0; i < ptSize; i++) {
						dom.vertex[i].normals = {
							(float)raw[(ptSize + i) * 3 + 0],
							(float)raw[(ptSize + i) * 3 + 1],
							(float)raw[(ptSize + i) * 3 + 2]
						};
					}
				}
				else {
					std::cout << "[Mesh] domain " << d << ": normals rebuilt from faces (nmlSize="
						<< nmlSize << ", vertexCount=" << ptSize << ")" << std::endl;

					std::vector<Maths::FVector3> accumulated(
						(size_t)ptSize,
						Maths::FVector3{ 0.0f, 0.0f, 0.0f }
					);
					for (size_t t = 0; t + 2 < dom.indices.size(); t += 3) {
						const uint32_t i0 = dom.indices[t];
						const uint32_t i1 = dom.indices[t + 1];
						const uint32_t i2 = dom.indices[t + 2];
						if (i0 >= ptSize || i1 >= ptSize || i2 >= ptSize) {
							continue;
						}
						const Maths::FVector3 e1
							= dom.vertex[i1].position - dom.vertex[i0].position;
						const Maths::FVector3 e2
							= dom.vertex[i2].position - dom.vertex[i0].position;
						const Maths::FVector3 faceNormal = Maths::FVector3::Cross(e1, e2);
						accumulated[i0] += faceNormal;
						accumulated[i1] += faceNormal;
						accumulated[i2] += faceNormal;
					}
					for (size_t i = 0; i < ptSize; i++) {
						dom.vertex[i].normals = accumulated[i].Length() > 1e-20f
							? Maths::FVector3::Normalize(accumulated[i])
							: Maths::FVector3{ 0.0f, 0.0f, 1.0f };
					}
				}
				out.push_back(std::move(dom));
			}
			return true;
		}

        void ReadSTEP(const char* filePath, Core::Engine& engine, Ecs::Scene* scene) {
            (void)engine;
            (void)scene;
            // The feature owns the shape; the external bridge creates its entity and the
            // presentation handle. The shape itself is read on the compute service thread via a job.
            Feature* feature = MOON::FeatureOps::Create("Feature3D", "Feature", "Feature", 0);
            Feature3D* topoActor = dynamic_cast<Feature3D*>(feature);
            if (topoActor == nullptr) {
                return;
            }
            // Where the shape came from is what a document writes for it: a shape on its
            // own is not something a document can hold, so the file is kept on the
            // feature and it is read again when the document is opened.
            topoActor->SetSourcePath(filePath);
            static MOON::System::JobSystem::Context ctx;
            static std::string path;
            path = filePath;
	        auto lamda=[=](JobDispatchArgs arg) { 
                ZoneScopedN("ReadSTEP");
                // STEP import is OCCT shape work too: run it on the shape thread, serialized
                // with the feature chain and the other shape operations.
                const std::string importPath = path;
                Part::TopoShape shape = FeatureComputeService::Get().RunSyncValue([importPath]() {
                    Part::TopoShape imported;
                    imported.importStep(importPath.c_str());
                    return imported;
                });
                // makeDone() updates the scene (FeatureEntity) and dispatches its shape work to
                // the compute service; take SceneLock for the scene side.
                MOON::FeatureEntity::SceneLock lock;
                topoActor->setTopoShape(std::move(shape));
                topoActor->makeDone();
		    };
	        MOON::System::JobSystem::Execute(ctx,lamda);
        }
		Core::Resources::MaterialAsset* LoadTestMat() {
			static Core::Resources::MaterialAsset* tempMat = nullptr;
			if (tempMat == nullptr) {
				tempMat = new Core::Resources::MaterialAsset();
				tempMat->SetMaterial(GetShaderService[":Shaders\\Standard.shader"]);
				// Overrides after SetShader: the state now starts from the material block.
				tempMat->SetBackfaceCulling(false);
				tempMat->SetCastShadows(false);
				tempMat->SetReceiveShadows(false);
				// IBL: the three pieces Filament's standard model reads.
				tempMat->SetProperty("u_Albedo", Maths::FVector4{ 1.0, 1.0, 1.0, 1.0 });
				tempMat->SetProperty("u_AlphaClippingThreshold", 1.0f);
				tempMat->SetProperty("u_Roughness", 0.3f);
				tempMat->SetProperty("u_Metallic", 0.8f);
				// Emission
				tempMat->SetProperty("u_EmissiveIntensity", 1.0f);
				tempMat->SetProperty("u_EmissiveColor", Maths::FVector3{ 0.0f,0.0f,0.0f });
				tempMat->CreateInstance();
			}

			return tempMat;
		}
        void IO::ReadSTEPBin(const char* filePath, Core::Engine& engine, Ecs::Scene* scene)
        {
			std::string  path(filePath);
			std::vector<LoadedDomain> domains;
			if (!LoadDomainsFromFile(path, domains) || domains.empty()) {
				std::cout << "[Mesh] ????: " << path << std::endl;
				return;
			}
			::Ecs::Entity const parent = engine.CreateEntity("");
			scene->AddEntity(parent);
			GetTreeViewSync.Add(parent);
			if (domains.size() > 0) {
				for (int i = 0;i < domains.size();i++) {
					::Ecs::Entity const actor = engine.CreateEntity("Domain_" + std::to_string(i));
					scene->AddEntity(actor);
					Ecs::SetParent(*scene, actor, parent);
					auto faceModel = new ::Rendering::Resources::Model(std::string("_faceModel") + std::to_string(i));

					// The model is a row of the scene's RenderableManager (stage S6).
					Ecs::SetModel(*scene, actor, faceModel);
					std::vector<::Rendering::Geometry::Vertex> meshVertices;
					meshVertices.reserve(domains[i].vertex.size());
					for (const auto& source : domains[i].vertex)
					{
						::Rendering::Geometry::Vertex vertex{};
						vertex.position[0] = source.position.x;
						vertex.position[1] = source.position.y;
						vertex.position[2] = source.position.z;
						vertex.normals[0] = source.normals.x;
						vertex.normals[1] = source.normals.y;
						vertex.normals[2] = source.normals.z;
						vertex.texCoords[0] = 0.0f;
						vertex.texCoords[1] = 0.0f;
						vertex.tangent[0] = 1.0f;
						vertex.tangent[1] = 0.0f;
						vertex.tangent[2] = 0.0f;
						vertex.bitangent[0] = 0.0f;
						vertex.bitangent[1] = 1.0f;
						vertex.bitangent[2] = 0.0f;
						meshVertices.push_back(vertex);
					}
					auto mesh = new ::Rendering::Resources::Mesh(meshVertices,
						domains[i].indices,
						0,
						::Rendering::Settings::EPrimitiveMode::TRIANGLES);

					// The model the row holds (stage S6): the same one Ecs::SetModel above put there.
					Ecs::ModelOf(*scene, actor)->AddMesh(mesh);
					Ecs::ModelOf(*scene, actor)->computeBoxAndShpere();

					Ecs::SetMaterialInstanceAtIndex(*scene, actor, 0, LoadTestMat()->CreateInstance());
					GetTreeViewSync.Add(actor);
				}
			}
        }
    }
}
