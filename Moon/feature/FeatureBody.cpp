
#include "feature/FeatureBody.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureBaseProfile.h"
#include "feature/ExtrudeFeature.h"
#include "feature/LinearPatternFeature.h"
#include "feature/LoftFeature.h"
#include "feature/HelixFeature.h"
#include "feature/MirrorFeature.h"
#include "feature/PipeFeature.h"
#include "feature/PolarPatternFeature.h"
#include "feature/SketcherFeature.h"
#include "core/log.h"
#include "core/geometry/GeometryService.h"
#include "core/callbackManager.h"
#include "TopoShape.h"
#include <Core/Engine.h>
#include "Core/Global/ServiceLocator.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include "renderer/Context.h"
#include <Ecs/Scene.h>
#include <Ecs/EntityInfoManager.h>
#include <algorithm>
#include <Standard_Failure.hxx>

namespace MOON {
	namespace
	{
		/** The bodies of the current scene, and the one new features join. They are a
		 * list rather than a single object because a scene holds several bodies (see the
		 * header); the active one is what the panels work in. */
		std::vector<std::unique_ptr<FeatureBody>>& Bodies()
		{
			static std::vector<std::unique_ptr<FeatureBody>> bodies;
			return bodies;
		}
		FeatureBody*& ActiveBody()
		{
			static FeatureBody* active = nullptr;
			return active;
		}

		/** Direct dependencies of a feature, asked from the geometry backend (the model
		 * links live there; the editor never dereferences a Feature). */
		std::vector<Geometry::FeatureHandle> DirectDependencies(
			Geometry::FeatureHandle p_feature)
		{
			GeometryService& geometry = GeometryService::Get();
			const Geometry::GeometryResult result = geometry.TakeResult(
				geometry.QueryFeatureDependencies(p_feature));
			return result.ok ? result.features : std::vector<Geometry::FeatureHandle>{};
		}
	}

	class FeatureBody::Internal {
	public:
		Internal(FeatureBody* f):self(f) {}
		~Internal() {}
	private:
		friend FeatureBody;
		FeatureBody* self = nullptr;
		std::vector<Geometry::FeatureHandle> featureList;
		/** How deep the recompute propagation currently is. */
		int populateDepth = 0;
	};
	FeatureBody::FeatureBody(const std::string& p_name) :mInternal(new Internal(this))
		, m_name(p_name)
	{
		// The body's node in the scene: the tree shows the body by it, and its features
		// hang under it. A body made before there is a scene simply has none yet.
		if (Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>()) {
			auto& context = GetService(Editor::Core::Context);
			if (auto* scene = context.sceneManager.GetCurrentScene()) {
				m_entity = context.engine.CreateEntity(p_name, "Body");
				scene->AddEntity(m_entity);
				return;
			}
		}
		const FeatureBody* self = this;
		createCallBack(CallBackManager::instance(), [self]() {
			// Only a body that is still there gets a node: this runs a frame later, and a
			// document that was closed in between took its bodies with it.
			for (const std::unique_ptr<FeatureBody>& body : Bodies()) {
				if (body.get() != self) {
					continue;
				}
				if (body->m_entity.isNull()) {
					auto& context = GetService(Editor::Core::Context);
					if (auto* scene = context.sceneManager.GetCurrentScene()) {
						body->m_entity = context.engine.CreateEntity(body->m_name, "Body");
						scene->AddEntity(body->m_entity);
						GetTreeViewSync.Refresh();
					}
				}
				break;
			}
			});
	}
	FeatureBody::~FeatureBody()
	{
		// The features should be gone by now: a body is taken apart by the document
		// (MoonDocument::close, and open when it replaces one). Nothing in the backend
		// Feature points back at the body; membership is this handle list hidden in
		// mInternal and answered by Containing().
		if (!m_entity.isNull() && Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>()) {
			auto& context = GetService(Editor::Core::Context);
			if (auto* scene = context.sceneManager.GetCurrentScene()) {
				if (scene->HasEntity(m_entity)) {
					context.engine.DelayDestroyEntity(m_entity);
				}
			}
		}
		delete mInternal;
	}

	const std::vector<FeatureBody*>& FeatureBody::All()
	{
		static std::vector<FeatureBody*> bodies;
		bodies.clear();
		for (const std::unique_ptr<FeatureBody>& body : Bodies()) {
			bodies.push_back(body.get());
		}
		return bodies;
	}

	FeatureBody* FeatureBody::Create(const std::string& p_name)
	{
		Bodies().push_back(std::make_unique<FeatureBody>(p_name));
		FeatureBody* body = Bodies().back().get();
		SetActive(body);
		return body;
	}

	FeatureBody* FeatureBody::Active()
	{
		if (ActiveBody() == nullptr && !Bodies().empty()) {
			ActiveBody() = Bodies().back().get();
		}
		if (ActiveBody() == nullptr) {
			// A scene that has no body yet gets its first one here, the way the single
			// body used to be made on demand: whoever creates the first feature gets a
			// body to put it in.
			return Create("Body");
		}
		return ActiveBody();
	}

	void FeatureBody::SetActive(FeatureBody* p_body)
	{
		ActiveBody() = p_body;
	}

	void FeatureBody::SetName(const std::string& p_name)
	{
		m_name = p_name;
		// The scene node is how the body appears in the tree, so it is renamed with it.
		if (Ecs::Scene* scene = GetScene())
		{
			::Ecs::EntityInfoManager& infos = scene->GetManagers().GetEntityInfoManager();
			if (infos.HasComponent(m_entity))
			{
				infos.SetName(m_entity, p_name);
			}
		}
	}

	Ecs::Scene* FeatureBody::GetScene() const
	{
		if (!Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>()) {
			return nullptr;
		}
		return GetService(Editor::Core::Context).sceneManager.GetCurrentScene();
	}

	std::string FeatureBody::UniqueName(const std::string& p_base)
	{
		const auto taken = [](const std::string& p_name) {
			for (const std::unique_ptr<FeatureBody>& body : Bodies()) {
				if (body != nullptr && body->m_name == p_name) {
					return true;
				}
			}
			return false;
			};
		if (!taken(p_base)) {
			return p_base;
		}
		for (int index = 1; index < 1000; ++index) {
			char text[16] = {};
			snprintf(text, sizeof(text), "%s%03d", p_base.c_str(), index);
			if (!taken(text)) {
				return text;
			}
		}
		return p_base;
	}

	FeatureBody* FeatureBody::OfEntity(::Ecs::Entity p_entity)
	{
		if (p_entity.isNull()) {
			return nullptr;
		}
		for (const std::unique_ptr<FeatureBody>& body : Bodies()) {
			if (body->m_entity == p_entity) {
				return body.get();
			}
		}
		return nullptr;
	}

	FeatureBody* FeatureBody::Containing(Geometry::FeatureHandle p_feature)
	{
		if (!p_feature) {
			return nullptr;
		}
		for (const std::unique_ptr<FeatureBody>& body : Bodies()) {
			const std::vector<Geometry::FeatureHandle>& handles
				= body->mInternal->featureList;
			if (std::find(handles.begin(), handles.end(), p_feature) != handles.end()) {
				return body.get();
			}
		}
		return nullptr;
	}



	std::vector<std::unique_ptr<FeatureBody>> FeatureBody::TakeAll()
	{
		ActiveBody() = nullptr;
		std::vector<std::unique_ptr<FeatureBody>> taken = std::move(Bodies());
		Bodies().clear();
		return taken;
	}

	void FeatureBody::Adopt(std::vector<std::unique_ptr<FeatureBody>> p_bodies)
	{
		Bodies() = std::move(p_bodies);
		ActiveBody() = Bodies().empty() ? nullptr : Bodies().back().get();
	}

	void FeatureBody::addFeatureHandle(Geometry::FeatureHandle p_feature)
	{
		if (!p_feature) {
			return;
		}
		if (std::find(mInternal->featureList.begin(), mInternal->featureList.end(), p_feature)
			== mInternal->featureList.end()) {
			mInternal->featureList.push_back(p_feature);
		}
	}

	bool FeatureBody::removeFeature(Geometry::FeatureHandle p_feature)
	{
		bool removed = false;
		if (p_feature) {
			const auto before = mInternal->featureList.size();
			mInternal->featureList.erase(
				std::remove(mInternal->featureList.begin(), mInternal->featureList.end(), p_feature),
				mInternal->featureList.end());
			removed = mInternal->featureList.size() != before;
			for (Geometry::FeatureHandle otherHandle : mInternal->featureList) {
				FeatureRef other(otherHandle);
				if (FeatureOps::BaseFeature(other) == FeatureRef(p_feature)) {
					FeatureOps::SetBaseFeature(other, FeatureRef{});
				}
			}
		}
		return removed;
	}

	void FeatureBody::populateFeature(FeatureRef p_feature)
	{
		if (!p_feature) {
			return;
		}
		FeatureOps::RebuildDependents(p_feature);
	}

	std::vector<Geometry::FeatureHandle> FeatureBody::getDependentsToRebuild(
		Geometry::FeatureHandle p_feature) const
	{
		if (!p_feature) {
			return {};
		}
		// The dependency links live on the backend model. The query returns the candidates
		// (the body's chain, in chain order) that depend on p_feature, so the editor keeps
		// only handles and never walks a backend pointer graph.
		GeometryService& geometry = GeometryService::Get();
		const Geometry::GeometryResult result = geometry.TakeResult(
			geometry.QueryDependentFeatures(p_feature, mInternal->featureList));
		return result.ok ? result.features : std::vector<Geometry::FeatureHandle>{};
	}

	void FeatureBody::rebuildFeature(Geometry::FeatureHandle p_feature)
	{
		if (!p_feature) {
			return;
		}
		// Nothing a feature throws may leave this function. Both families have to be named:
		// the kernel reports a null input as a Base::Exception (Part::NullShapeException,
		// say), which is not a Standard_Failure.
		try {
			if (!FeatureOps::ExecuteRefineCommit(FeatureRef(p_feature))) {
				CORE_ERROR("[FeatureBody] {0} could not be built",
					FeatureOps::FeatureName(FeatureRef(p_feature)));
			}
		}
		catch (const Base::Exception& e) {
			CORE_ERROR("[FeatureBody] {0}: {1}",
				FeatureOps::FeatureName(FeatureRef(p_feature)), e.what());
		}
		catch (Standard_Failure& e) {
			CORE_ERROR("[FeatureBody] {0}: {1}",
				FeatureOps::FeatureName(FeatureRef(p_feature)), e.GetMessageString());
		}
	}

	bool FeatureBody::moveFeature(Geometry::FeatureHandle p_feature, int p_index)
	{
		if (!p_feature) {
			return false;
		}
		GeometryService& geometry = GeometryService::Get();
		const std::vector<Geometry::FeatureHandle> current = mInternal->featureList;
		const int count = static_cast<int>(current.size());
		if (count < 2) {
			return false;
		}
		p_index = std::clamp(p_index, 0, count - 1);
		int from = -1;
		for (int i = 0; i < count; ++i) {
			if (current[i] == p_feature) {
				from = i;
				break;
			}
		}
		if (from < 0 || from == p_index) {
			return false;
		}

		// Which features are stacked on the chain, i.e. whose base is the 3D feature
		// before them: those are the ones a new order has to re-derive the base of. A
		// datum keeps the support it was picked on instead (a shape, not a position), so
		// it is not one of them.
		std::vector<Geometry::FeatureHandle> stackedOnTheChain;
		{
			Geometry::FeatureHandle previous3D{};
			for (Geometry::FeatureHandle candidate : current) {
				if (geometry.IsFeature3D(candidate)) {
					if (previous3D
						&& FeatureOps::BaseFeature(FeatureRef(candidate))
							== FeatureRef(previous3D)) {
						stackedOnTheChain.push_back(candidate);
					}
					previous3D = candidate;
				}
			}
		}

		// The order a move would leave behind, and the check that nothing ends up above
		// what it is built from: a profile, a path or a shape that comes later cannot be
		// resolved at all, so flying blind here would build half a document.
		std::vector<Geometry::FeatureHandle> order = current;
		order.erase(order.begin() + from);
		order.insert(order.begin() + p_index, p_feature);
		for (int i = 0; i < static_cast<int>(order.size()); ++i) {
			for (Geometry::FeatureHandle dependency : DirectDependencies(order[i])) {
				const auto at = std::find(order.begin(), order.end(), dependency);
				if (at != order.end() && std::distance(order.begin(), at) > i) {
					CORE_WARN(
						"[FeatureBody] {0} stays where it is: {1} is built from it, and "
						"moving it there would put it after {2}",
						FeatureOps::FeatureName(FeatureRef(p_feature)),
						FeatureOps::FeatureName(FeatureRef(order[i])),
						FeatureOps::FeatureName(FeatureRef(dependency)));
					return false;
				}
			}
		}

		mInternal->featureList = order;

		// The chain is the order, so the bases are re-derived from the new places: a
		// feature sits on the 3D feature before it, and one that ends up first in the
		// chain has nothing below it.
		for (Geometry::FeatureHandle candidate : stackedOnTheChain) {
			if (std::find(order.begin(), order.end(), candidate) == order.end()) {
				continue;
			}
			const FeatureRef candidateRef(candidate);
			const FeatureRef previousBase = FeatureOps::BaseFeature(candidateRef);
			if (setBaseFeatureFor(candidateRef) == false) {
				FeatureOps::SetBaseFeature(candidateRef, FeatureRef{});
			}
			if (FeatureOps::BaseFeature(candidateRef) != previousBase) {
				// The elements it referred to are named after the shape it sat on: those
				// names belong to the old base and would only be resorted to as a wrong
				// guess on the new one, so they are dropped and taken again.
				FeatureOps::SetReferenceNames(
					candidateRef, std::vector<std::vector<std::string>>{});
			}
		}

		// Everything from the new place of the moved feature on is rebuilt, in the order
		// it now has.
		for (int i = std::min(from, p_index); i < static_cast<int>(order.size()); ++i) {
			rebuildFeature(order[i]);
		}
		// The tree shows the chain in this order, so it is redrawn from it.
		GetTreeViewSync.Refresh();
		return true;
	}

	Geometry::FeatureHandle FeatureBody::getLastBaseFeature(
		Geometry::FeatureHandle p_target)
	{
		const std::vector<Geometry::FeatureHandle>& chain = mInternal->featureList;
		if (chain.size() > 0) {
			for (int i = static_cast<int>(chain.size()) - 1; i >= 0; i--) {
				if (chain[i] == p_target) {
					for (int k = i - 1; k >= 0; k--) {
						if (GeometryService::Get().IsFeature3D(chain[k])) {
							return chain[k];
						}
					}
				}
			}
		}
		return {};
	}
	bool FeatureBody::setBaseFeatureFor(FeatureRef p_feature)
	{
		if (p_feature) {
			const Geometry::FeatureHandle baseFeature
				= getLastBaseFeature(p_feature.GetGeometryHandle());
			if (baseFeature) {
				FeatureOps::SetBaseFeature(p_feature, FeatureRef(baseFeature));
				return true;
			}
		}
		return false;
	}
	const std::vector<Geometry::FeatureHandle>& FeatureBody::getFeatureHandles() const
	{
		return mInternal->featureList;
	}

	std::vector<FeatureRef> FeatureBody::getFeatureRefs() const
	{
		std::vector<FeatureRef> features;
		features.reserve(mInternal->featureList.size());
		for (Geometry::FeatureHandle handle : mInternal->featureList) {
			features.push_back(FeatureRef(handle));
		}
		return features;
	}

}
