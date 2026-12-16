
#include "feature/FeatureBody.h"
#include "feature/FeatureLinks.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "core/log.h"
#include "core/callbackManager.h"
#include "core/EcsContext.h"
#include "TopoShape.h"
#include "Core/Global/ServiceLocator.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include "renderer/Context.h"
#include <Ecs/Scene.h>
#include <algorithm>
#include <Standard_Failure.hxx>

namespace
{
	/** The features a feature is built from: the shape it is stacked on, the profile it
	 * is made of, a pipe's path, the face a pad ends at, and the instances a pattern
	 * repeats. Each of them has to be built before it, which is what a move has to keep
	 * true. */
	std::vector<MOON::Feature*> DependenciesOf(MOON::Feature* p_feature)
	{
		std::vector<MOON::Feature*> dependencies;
		if (p_feature == nullptr) {
			return dependencies;
		}
		const auto add = [&dependencies](MOON::Feature* p_dependency) {
			if (p_dependency != nullptr
				&& std::find(dependencies.begin(), dependencies.end(), p_dependency)
					== dependencies.end()) {
				dependencies.push_back(p_dependency);
			}
		};
		add(p_feature->getBaseFeature());
		// The profile is a link of the row: a feature that is no longer a
		// FeatureBaseProfile subclass (every type ported in stage S5) still has one.
		add(MOON::GetProfile(*p_feature));
		if (MOON::FeatureOps::IsType(*p_feature, "PipeFeature")) {
			add(MOON::FeatureOps::PipeSpine(*p_feature));
		}
		if (MOON::FeatureOps::IsType(*p_feature, "ExtrudeFeature")) {
			add(MOON::FeatureOps::ExtrudeUpToFaceFeature(*p_feature));
		}
		if (MOON::FeatureOps::IsType(*p_feature, "PolarPatternFeature")) {
			for (MOON::Feature* original : MOON::GetOriginals(*p_feature)) {
				add(original);
			}
		}
		if (MOON::FeatureOps::IsType(*p_feature, "LinearPatternFeature")) {
			for (MOON::Feature* original : MOON::GetOriginals(*p_feature)) {
				add(original);
			}
		}
		if (MOON::FeatureOps::IsType(*p_feature, "MirrorFeature")) {
			for (MOON::Feature* original : MOON::GetOriginals(*p_feature)) {
				add(original);
			}
		}
		// A loft is built through every section it was given, not only through the profile
		// it takes as the first one: editing one of those sketches has to reach it. The
		// sections are a link in the feature's row now (FeatureLinks), not a member.
		if (MOON::FeatureOps::IsType(*p_feature, "LoftFeature")) {
			for (MOON::Feature* section : MOON::GetSections(*p_feature)) {
				add(section);
			}
		}
		// A helix winds around its axis, so a datum line that moves it is a dependency as
		// well.
		if (MOON::FeatureOps::IsType(*p_feature, "HelixFeature")) {
			add(MOON::FeatureOps::HelixAxisFeature(*p_feature));
		}
		return dependencies;
	}
}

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
	}

	class FeatureBody::Internal {
	public:
		Internal(FeatureBody* f):self(f) {}
		~Internal() {}
	private:
		friend FeatureBody;
		FeatureBody* self = nullptr;
		std::vector<Feature*>featureList;
		/** How deep the recompute propagation currently is. */
		int populateDepth = 0;
	};
	FeatureBody::FeatureBody(const std::string& p_name) :mInternal(new Internal(this))
		, m_name(p_name)
	{
		// The anchor is the body's node in the scene: the tree shows the body by it, and
		// the features of the body hang under it. A body made before there is a scene
		// simply has none yet.
		//
		// "New Project" is the case that matters here: it makes the first body the moment
		// the workspace is asked for, which is before the viewport that owns the scene has
		// come up - and asking for the service the scene lives in by then throws (that is
		// what used to take the application down on the way into a new project). The node
		// is made from the queue the viewport drains on its first frame instead, so the
		// body is there at once and its node joins the tree a frame later.
		if (Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>()) {
			auto& context = GetService(Editor::Core::Context);
			if (auto* scene = context.sceneManager.GetCurrentScene()) {
				// The body's own entity is its node's: the row in BodyManager is keyed by it
				// (see docs/FeatureRebuild.md), so there is no separate actor pointer.
				m_entity = context.engine.CreateEntity(p_name, "Body");
				scene->AddEntity(m_entity);
				MirrorToBodyData();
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
						body->MirrorToBodyData();
						// It joins the tree here rather than where the body was made: the
						// tree shows a body by its node, and until now there was none.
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
		// (MoonDocument::close, and open when it replaces one), and that takes every
		// feature out of the scene with it. This is the net under a body that is dropped
		// while it still lists features: they are actors of the scene and would go on
		// living in it, and a feature left pointing at a body that is gone takes the
		// process down when it goes itself (see Feature::~Feature). The list is walked
		// rather than modified: forgetting is only about the feature's own pointer.
		for (Feature* feature : mInternal->featureList) {
			if (feature != nullptr) {
				feature->forgetBody();
			}
		}
		// A body is destroyed while its scene is still up: that is how the document takes
		// its bodies apart, closing one and replacing one alike. The node is the body's own
		// entity (m_entity). The context is asked only when it is still there: a body held
		// by the static list dies during static teardown, after the editor's services may
		// already be gone.
		if (Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>()) {
			auto& context = GetService(Editor::Core::Context);
			if (auto* scene = context.sceneManager.GetCurrentScene()) {
				if (!m_entity.isNull() && scene->HasEntity(m_entity)) {
					// Deferred: the node and everything under it goes on the engine's next tick.
					context.engine.DelayDestroyEntity(m_entity);
				}
			}
		}
		// The row is the manager's and holds no pointer into this object: it is released by
		// Gc or when the manager goes. It is not destroyed here on purpose - these
		// destructors run during static teardown, where the EcsContext singleton's own
		// destruction order is not specified.
		delete mInternal;
	}

	BodyData* FeatureBody::Row() const
	{
		if (m_entity.isNull()) {
			return nullptr;
		}
		return GetEcsContext.GetBodyManager().Find(m_entity);
	}

	Feature* FeatureBody::FeatureOfEntity(::Ecs::Entity p_entity) const
	{
		if (p_entity.isNull()) {
			return nullptr;
		}
		// The chain is the truth, by entity: a feature is its entity and its rows, not the actor
		// that used to carry it (docs/FeatureRebuild.md §4b). A feature that is out of the scene
		// - a task panel rolls its own back while it is open - is in this list all the same, and
		// dropping it here would shorten the visible chain under the user's hands.
		for (Feature* feature : mInternal->featureList) {
			if (feature != nullptr && feature->GetEntity() == p_entity) {
				return feature;
			}
		}
		return nullptr;
	}

	const std::string& FeatureBody::GetName() const
	{
		if (BodyData const* row = Row()) {
			return row->name;
		}
		return m_name;
	}

	::Ecs::Scene* FeatureBody::GetScene() const
	{
		return Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>()
			? GetService(Editor::Core::Context).sceneManager.GetCurrentScene()
			: nullptr;
	}

	bool FeatureBody::EnsureBodyRow()
	{
		MOON::EcsManager<BodyData>& bodies = GetEcsContext.GetBodyManager();
		if (m_entity.isNull()) {
			// A body made before the scene exists ("New Project") has no node yet; it gets
			// its entity - and with it its row - when the node is made.
			return false;
		}
		if (!bodies.HasComponent(m_entity)) {
			bodies.Create(m_entity);
		}
		return true;
	}

	void FeatureBody::MirrorToBodyData()
	{
		MOON::EcsManager<BodyData>& bodies = GetEcsContext.GetBodyManager();
		if (!EnsureBodyRow()) {
			return;
		}
		BodyData& data = bodies.GetData(bodies.GetInstance(m_entity));
		data.name = m_name;
		data.anchor = m_entity;
		data.chain.clear();
		data.chain.reserve(mInternal->featureList.size());
		for (Feature* feature : mInternal->featureList) {
			if (feature != nullptr) {
				data.chain.push_back(feature->GetEntity());
			}
		}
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
		// The node is how the body appears in the scene and in the tree, so it is renamed along
		// with the body: its name is the scene's info-manager row (stage C of
		// docs/FeatureRebuild.md).
		if (Ecs::Scene* scene = GetScene(); scene != nullptr && !m_entity.isNull()) {
			scene->GetManagers().GetEntityInfoManager().SetName(m_entity, p_name);
		}
		MirrorToBodyData();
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
			// Compared by entity, not by pointer: the node can be re-made, and the id is
			// what the body is (see BodyData).
			if (!body->m_entity.isNull() && body->m_entity == p_entity) {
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

	void FeatureBody::addFeature(Feature* feature)
	{
		if (feature) {
			mInternal->featureList.push_back(feature);
			// The chain of the row is what getFeatures() - and so a save - reads: a feature
			// listed here without being mirrored would be left out of the document.
			MirrorToBodyData();
		}
	}

	bool FeatureBody::removeFeature(Feature* feature)
	{
		if (feature) {
			int k = 0;
			for (int i = 0;i < mInternal->featureList.size();i++) {
				if (mInternal->featureList[i] != feature) {
					mInternal->featureList[k++] = mInternal->featureList[i];
				}
			}
			mInternal->featureList.resize(k);
			for (int i = 0;i < mInternal->featureList.size();i++) {
				if (mInternal->featureList[i]->getBaseFeature() == feature) {
					mInternal->featureList[i]->setBaseFeature(nullptr);
				}
			}
			MirrorToBodyData();
		}
		return false;
	}

	void FeatureBody::populateFeature(Feature* feature)
	{
		if (feature == nullptr) {
			return;
		}
		// makeDone() of a recomputed feature calls back into here, so the propagation is
		// recursive. A feature that ends up depending on something built from itself -
		// a sketch that projects an edge of the very pad it is the profile of, for
		// instance - makes that recursion cyclic, and the depth is what turns it into a
		// warning instead of a stack overflow.
		constexpr int kMaxPopulateDepth = 32;
		if (mInternal->populateDepth >= kMaxPopulateDepth) {
			CORE_WARN(
				"[FeatureBody] the feature graph looks cyclic around {0}; the recompute "
				"was stopped",
				feature->GetName());
			return;
		}
		++mInternal->populateDepth;

		std::vector<Feature*>stack;
		stack.push_back(feature);
		while (!stack.empty()) {
			Feature* curFeature = stack.back(); stack.pop_back();
			for (int i = 0; i < mInternal->featureList.size(); i++) {
				// What a feature is built from is what DependenciesOf() knows - the shape
				// below, the profile, a pipe's path, a loft's sections, the axis of a
				// helix, the faces and instances the other features link. A rebuild of
				// one of those reaches the feature here; anything that is not in that
				// list is left alone.
				const std::vector<Feature*> dependencies
					= DependenciesOf(mInternal->featureList[i]);
				if (std::find(dependencies.begin(), dependencies.end(), curFeature)
					!= dependencies.end()) {
					rebuildFeature(mInternal->featureList[i]);
				}
			}
		}

		--mInternal->populateDepth;
	}

	void FeatureBody::rebuildFeature(Feature* p_feature)
	{
		if (p_feature == nullptr) {
			return;
		}
		// Nothing a feature throws may leave this function: it is reached from makeDone(),
		// which is reached from execute(), so there is no caller left to catch anything
		// and an escaping exception ends the application. Both families have to be named:
		// the kernel reports a null input as a Base::Exception (Part::NullShapeException,
		// say), which is not a Standard_Failure - and a feature that is asked to build
		// before its own input exists runs into one of them while a document is read.
		try {
			// Through the operation table (feature/FeatureOps.h): this is the recompute of a
			// chain, the path every build of a document goes through.
			if (!FeatureOps::Execute(*p_feature)) {
				CORE_ERROR("[FeatureBody] {0} could not be built", p_feature->GetName());
			}
		}
		catch (const Base::Exception& e) {
			CORE_ERROR("[FeatureBody] {0}: {1}", p_feature->GetName(), e.what());
		}
		catch (Standard_Failure& e) {
			CORE_ERROR("[FeatureBody] {0}: {1}", p_feature->GetName(), e.GetMessageString());
		}
		try {
			p_feature->makeDone();
		}
		catch (const Base::Exception& e) {
			CORE_ERROR("[FeatureBody] {0}: {1}", p_feature->GetName(), e.what());
		}
		catch (Standard_Failure& e) {
			CORE_ERROR("[FeatureBody] {0}: {1}", p_feature->GetName(), e.GetMessageString());
		}
	}

	bool FeatureBody::moveFeature(Feature* feature, int p_index)
	{
		if (feature == nullptr) {
			return false;
		}
		const int count = static_cast<int>(mInternal->featureList.size());
		if (count < 2) {
			return false;
		}
		p_index = std::clamp(p_index, 0, count - 1);
		int from = -1;
		for (int i = 0; i < count; ++i) {
			if (mInternal->featureList[i] == feature) {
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
		std::vector<Feature*> stackedOnTheChain;
		{
			Feature* previous3D = nullptr;
			for (Feature* candidate : mInternal->featureList) {
				// Every feature is the same class now (the per-type classes are gone, stage
				// S5): what makes one "3D" is that the next feature was built on it.
				if (previous3D != nullptr && candidate->getBaseFeature() == previous3D) {
					stackedOnTheChain.push_back(candidate);
				}
				previous3D = candidate;
			}
		}

		// The order a move would leave behind, and the check that nothing ends up above
		// what it is built from: a profile, a path or a shape that comes later cannot be
		// resolved at all, so flying blind here would build half a document.
		std::vector<Feature*> order = mInternal->featureList;
		order.erase(order.begin() + from);
		order.insert(order.begin() + p_index, feature);
		for (int i = 0; i < static_cast<int>(order.size()); ++i) {
			for (Feature* dependency : DependenciesOf(order[i])) {
				const auto at = std::find(order.begin(), order.end(), dependency);
				if (at != order.end() && std::distance(order.begin(), at) > i) {
					CORE_WARN(
						"[FeatureBody] {0} stays where it is: {1} is built from it, and "
						"moving it there would put it after {2}",
						feature->GetName(),
						order[i]->GetName(),
						dependency->GetName());
					return false;
				}
			}
		}

		mInternal->featureList = order;
		// The chain of the row is the chain: a reorder that is not mirrored is one the
		// document (and the tree) would not see.
		MirrorToBodyData();

		// The chain is the order, so the bases are re-derived from the new places: a
		// feature sits on the 3D feature before it, and one that ends up first in the
		// chain has nothing below it.
		for (Feature* candidate : stackedOnTheChain) {
			if (std::find(mInternal->featureList.begin(), mInternal->featureList.end(), candidate)
				== mInternal->featureList.end()) {
				continue;
			}
			Feature* previousBase = candidate->getBaseFeature();
			if (setBaseFeatureFor(candidate) == false) {
				candidate->setBaseFeature(nullptr);
			}
			if (candidate->getBaseFeature() != previousBase) {
				// The elements it referred to are named after the shape it sat on: those
				// names belong to the old base and would only be resorted to as a wrong
				// guess on the new one, so they are dropped and taken again.
				candidate->setReferenceNames({});
			}
		}

		// Everything from the new place of the moved feature on is rebuilt, in the order
		// it now has.
		for (int i = std::min(from, p_index); i < static_cast<int>(mInternal->featureList.size()); ++i) {
			rebuildFeature(mInternal->featureList[i]);
		}
		// The tree shows the chain in this order, so it is redrawn from it.
		GetTreeViewSync.Refresh();
		return true;
	}

	Feature* FeatureBody::getLastBaseFeature(Feature* target)
	{
		if (mInternal->featureList.size() > 0) {
			for (int i = mInternal->featureList.size()-1;i>=0;i--) {
				if (mInternal->featureList[i] == target) {
					for (int k = i - 1; k >= 0; k--) {
						// Every feature is a 3D one now (one class, stage S5): the previous
						// entry of the chain is the shape this one is built on.
						if (mInternal->featureList[k] != nullptr) {
							return mInternal->featureList[k];
						}
					}
				}
			}
		}
		return nullptr;
	}
	bool FeatureBody::setBaseFeatureFor(Feature* feature)
	{
		if (feature) {
			Feature* baseFeature=getLastBaseFeature(feature);
			if (baseFeature) {
				feature->setBaseFeature(baseFeature);
				return true;
			}
		}
		return false;
	}
	std::vector<Feature*> FeatureBody::getFeatures() const
	{
		// The chain is the row's (entities, see docs/FeatureRebuild.md); everything above
		// this works with editor objects, so they are resolved here. A body without a row
		// yet (made before its scene) falls back to the list, which is still written
		// alongside.
		BodyData const* row = Row();
		if (row == nullptr) {
			return mInternal->featureList;
		}
		std::vector<Feature*> features;
		features.reserve(row->chain.size());
		for (::Ecs::Entity const entity : row->chain) {
			if (Feature* feature = FeatureOfEntity(entity)) {
				features.push_back(feature);
			}
		}
		// A row that came back shorter than the list means an entry could not be resolved
		// (or the row is stale): the list is the wider answer, and a document must never be
		// written with features silently left out of its chain.
		if (features.size() != mInternal->featureList.size()) {
			return mInternal->featureList;
		}
		return features;
	}
	void FeatureBody::setFeatures(const std::vector<Feature*>& p_features)
	{
		mInternal->featureList = p_features;
		MirrorToBodyData();
	}
	void FeatureBody::clear()
	{
		// The actors go with the features: RemoveFromScene takes a feature's actor - and,
		// through the scene, the render anchors and the topology actors hanging under it -
		// out of the scene. The features themselves are deleted afterwards, from a copy,
		// because a destructor unlists itself from the very list being walked.
		const std::vector<Feature*> features = mInternal->featureList;
		for (Feature* feature : features) {
			if (feature != nullptr) {
				feature->RemoveFromScene();
			}
		}
		for (Feature* feature : features) {
			delete feature;
		}
		mInternal->featureList.clear();
		MirrorToBodyData();
	}
}
