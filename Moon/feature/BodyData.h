#pragma once

// BodyData: one body of a document, as data (see docs/FeatureRebuild.md).
//
// A body is the chain: the order of `chain` *is* the modelling order, and it is what the
// document writes (features under <Body>, in their order). It used to be a list of `Feature*`
// inside `FeatureBody`, which is why the body could not outlive its objects; an entity list
// does not have that problem, and a deleted feature reads as "no longer alive".
//
// `anchor` is the scene entity the body is shown as (the old `FeatureBody::GetAnchor`): the
// tree hangs the features under it, and its transform moves the body as a whole.

#include <Ecs/Entity.h>

#include <string>
#include <vector>

namespace MOON
{
	struct BodyData
	{
		std::string name;
		/// The features of the chain, in modelling order.
		std::vector<::Ecs::Entity> chain;
		/// The entity this body is shown as (the tree node the features hang under).
		::Ecs::Entity anchor;
	};
}
