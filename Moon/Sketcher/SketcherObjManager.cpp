#include "Sketcher/SketcherObjManager.h"
#include "Sketcher/SketcherObj.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include <memory>
#include <vector>
namespace MOON {
	class SketcherObjManager::SketcherObjManagerInternal {
	public:
		SketcherObjManagerInternal(SketcherObjManager* s):self(s) {

		}
		~SketcherObjManagerInternal() {

		}
	private:
		friend SketcherObjManager;
		SketcherObjManager* self = nullptr;
		SketcherObj* currentSketcherObj = nullptr;
		Feature* currentSketcher = nullptr;
		std::vector<Feature*>sketchers;
	};
	SketcherObjManager& SketcherObjManager::instance() {
		static SketcherObjManager sketcherManager;
		return sketcherManager;
	}
	SketcherObjManager::~SketcherObjManager()
	{
		delete mInternal;
	}
	Feature* SketcherObjManager::CreateSketcherFeature()
	{
		Feature* ptr = MOON::FeatureOps::Create("SketcherFeature", "sketcher", "Sketcher", 0);
		mInternal->sketchers.push_back(ptr);;
		return ptr;
	}
	Feature* SketcherObjManager::GetCurrentActiveSketcherFeature()
	{
		return mInternal->currentSketcher;
	}
	Feature* SketcherObjManager::GetLastSketcherFeature()
	{
		if(mInternal->sketchers.size()>0)
		return mInternal->sketchers.back();
		return nullptr;
	}
	SketcherObj* SketcherObjManager::GetCurrentActiveSketcherObj()
	{
		auto feature = GetCurrentActiveSketcherFeature();
		if (feature) {
			return MOON::FeatureOps::SketcherObjectOf(*feature);
		}
		return nullptr;
	}
	void SketcherObjManager::setCurrentActiveSketcherFeature(Feature* obj)
	{
		for (int i = 0; i < mInternal->sketchers.size(); i++) {
			if (mInternal->sketchers[i] == obj) {
				mInternal->currentSketcher = obj;
			}
		}
	}
	void SketcherObjManager::addSketcherFeature(Feature* p_feature)
	{
		if (p_feature == nullptr) {
			return;
		}
		for (Feature* known : mInternal->sketchers) {
			if (known == p_feature) {
				return;
			}
		}
		mInternal->sketchers.push_back(p_feature);
	}
	void SketcherObjManager::removeSketcherFeature(Feature* p_feature)
	{
		if (p_feature == nullptr) {
			return;
		}
		for (int i = 0; i < static_cast<int>(mInternal->sketchers.size()); ++i) {
			if (mInternal->sketchers[i] == p_feature) {
				mInternal->sketchers.erase(mInternal->sketchers.begin() + i);
				break;
			}
		}
		if (mInternal->currentSketcher == p_feature) {
			mInternal->currentSketcher = nullptr;
		}
	}
	std::vector<SketcherObj*> SketcherObjManager::GetAllSketcherObjs()
	{
		std::vector<SketcherObj*>res;
		//for (int i = 0;i < mInternal->sketchers.size();i++) {
		//	res.push_back(mInternal->sketchers[i].get());
		//}
		return res;
	}

	SketcherObj* SketcherObjManager::CreateSketcherObj()
	{
		Feature* ptr = MOON::FeatureOps::Create("SketcherFeature", "sketcher", "Sketcher", 0);
		mInternal->sketchers.push_back(ptr);
		return MOON::FeatureOps::SketcherObjectOf(*ptr);
	}
	SketcherObjManager::SketcherObjManager():mInternal(new SketcherObjManagerInternal(this))
	{
	}
}
